#include "evaluate.hpp"

#include <CLI/CLI.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "foreshock/parse.hpp"
#include "num.hpp"
#include "store.hpp"
#include "time.hpp"

namespace {

using namespace engine;

struct Args {
    std::string model = "band-power";
    std::uint32_t window_s = 600;
    std::vector<float> threshold;
    bool detail = false;
    std::string db = "host=localhost user=foreshock password=foreshock-dev dbname=foreshock";
};

std::string minutes(double s) { return fixed(s / 60.0, 1) + " min"; }

std::string join(const std::vector<std::string>& parts, const char* separator) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) out += separator;
        out += parts[i];
    }
    return out;
}

int run(const Args& a) {
    if (std::any_of(a.threshold.begin(), a.threshold.end(),
                    [](float t) { return !std::isfinite(t); })) {
        throw std::runtime_error("--threshold values must be numbers");
    }
    Store store = Store::connect(a.db);
    std::vector<Case> cases;
    std::vector<std::string> unscored;
    std::optional<std::pair<std::string, std::int64_t>> latest_end;
    for (const Event& e : store.events()) {
        if (latest_end && e.starts_us <= latest_end->second) {
            std::fprintf(stderr,
                         "evaluate: event %s overlaps %s; their shared windows count in both\n",
                         e.id.c_str(), latest_end->first.c_str());
        }
        if (!latest_end || e.ends_us > latest_end->second) latest_end.emplace(e.id, e.ends_us);
        std::optional<Label> label = parse_label(e.label);
        if (!label) {
            throw std::runtime_error("event " + e.id + " has unknown label " + e.label);
        }
        auto rows = store.event_scores(a.model, a.window_s, e.starts_us, e.ends_us);
        std::vector<std::pair<std::string, std::vector<Point>>> by_source;
        for (auto& [source, p] : rows) {
            if (!by_source.empty() && by_source.back().first == source) {
                by_source.back().second.push_back(p);
            } else {
                by_source.emplace_back(std::move(source), std::vector<Point>{p});
            }
        }
        std::vector<std::string> sampled = store.sampled_sources(e.starts_us, e.ends_us);
        std::size_t missing = 0;
        for (const std::string& source : sampled) {
            if (std::none_of(by_source.begin(), by_source.end(),
                             [&source](const auto& s) { return s.first == source; })) {
                unscored.push_back(e.id + " on " + source);
                ++missing;
            }
        }
        if (by_source.empty() && missing == 0) unscored.push_back(e.id + " (no samples)");
        for (auto& [source, points] : by_source) {
            cases.push_back(Case{e.id, std::move(source), *label, e.starts_us, e.ends_us,
                                 static_cast<std::int64_t>(a.window_s) * 1'000'000,
                                 std::move(points)});
        }
    }
    auto count = [&cases](Label l) {
        return std::count_if(cases.begin(), cases.end(),
                             [l](const Case& c) { return c.label == l; });
    };
    std::fprintf(stderr,
                 "evaluate: model %s, window %u s; %td instability and %td normal case(s) (event x "
                 "source)\n",
                 a.model.c_str(), a.window_s, count(Label::Instability), count(Label::Normal));
    if (!unscored.empty()) {
        std::fprintf(stderr,
                     "evaluate: left out, not scored: %s; load samples and run the engine over "
                     "their range\n",
                     join(unscored, ", ").c_str());
    }
    if (cases.empty()) throw std::runtime_error("nothing to evaluate");

    std::puts("threshold  detected  median lead  false alarms  normal scored  per month");
    for (float t : a.threshold) {
        Summary s = summarise(cases, t);
        std::string detected = std::to_string(s.detected) + "/" + std::to_string(s.instability);
        std::string lead = s.median_lead_s ? minutes(*s.median_lead_s) : "-";
        std::string normal = fixed(s.normal_s / 3600.0, 1) + " h";
        auto rate = s.false_alarms_per_month();
        std::string per_month = rate ? fixed(*rate, 1) : "-";
        std::printf("%s  %8s  %11s  %12zu  %13s  %9s\n", fixed(t, 1, 9).c_str(), detected.c_str(),
                    lead.c_str(), s.false_alarms, normal.c_str(), per_month.c_str());
        if (!a.detail) continue;
        for (const Case& c : cases) {
            Outcome o = assess(c, t);
            std::string what;
            if (const auto* i = std::get_if<InstabilityOutcome>(&o)) {
                if (i->first_alarm_us && i->lead_s) {
                    what = "first alarm " + utc(*i->first_alarm_us) + ", " + minutes(*i->lead_s) +
                           " before the end" +
                           (i->at_start ? " (already above at the first window: the lead "
                                          "depends on where the event starts)"
                                        : "");
                } else {
                    what = "missed";
                }
            } else {
                const auto& n = std::get<NormalOutcome>(o);
                what = std::to_string(n.alarms) + " false alarm(s) in " +
                       fixed(n.scored_s / 3600.0, 1) + " h";
            }
            std::printf("           %s %s: %s\n", c.event.c_str(), c.source.c_str(), what.c_str());
        }
    }
    return 0;
}

int cli(int argc, char** argv) {
    CLI::App app{
        "Scores the stored windows of one model against the labelled events: detections, lead "
        "time and false alarms per threshold"};
    Args a;
    std::vector<std::string> thresholds{"10", "20", "30", "40", "50", "60", "70", "80", "90"};
    app.add_option("--model", a.model)->capture_default_str();
    app.add_option("--window-s", a.window_s)->capture_default_str();
    app.add_option("--threshold", thresholds, "comma-separated score thresholds")
        ->delimiter(',')
        ->capture_default_str();
    app.add_flag("--detail", a.detail, "one line per event and source for each threshold");
    app.add_option("--db", a.db)->envname("FORESHOCK_DB");
    CLI11_PARSE(app, argc, argv);
    for (const std::string& text : thresholds) {
        auto t = foreshock::parse_float(text);
        if (!t) {
            std::fprintf(stderr,
                         "error: invalid value '%s' for '--threshold <THRESHOLD>': invalid float "
                         "literal\n\nFor more information, try '--help'.\n",
                         text.c_str());
            return 2;
        }
        a.threshold.push_back(*t);
    }
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    return run(a);
}

}

int main(int argc, char** argv) {
    try {
        return cli(argc, argv);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Error: %s\n", e.what());
    } catch (...) {
        std::fputs("Error: unexpected failure\n", stderr);
    }
    return 1;
}
