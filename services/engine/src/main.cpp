#include <CLI/CLI.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "band_power.hpp"
#include "follow.hpp"
#include "foreshock/number.hpp"
#include "model.hpp"
#include "num.hpp"
#include "prony.hpp"
#include "risk.hpp"
#include "store.hpp"
#include "time.hpp"
#include "voltage.hpp"
#include "window.hpp"

namespace {

using namespace engine;

struct Args {
    std::optional<std::string> source;
    std::optional<std::string> from;
    std::optional<std::string> to;
    bool follow = false;
    std::uint32_t window_s = 600;
    std::uint32_t step_s = 60;
    double max_gap_s = 2.0;
    std::string model = "band-power";
    std::string db = "host=localhost user=foreshock password=foreshock-dev dbname=foreshock";
};

constexpr std::int64_t CONFIRM_WITHIN_US = 60'000'000;

struct Live {
    Buffer buffer;
    std::optional<std::int64_t> scored_us;
    std::optional<Scored> last;
    std::string skip;
};

std::unique_ptr<Model> make_model(const std::string& name) {
    if (name == "band-power") return std::make_unique<BandPower>();
    if (name == "prony") return std::make_unique<Prony>();
    if (name == "risk") return std::make_unique<Risk>();
    if (name == "voltage") return std::make_unique<Voltage>();
    throw std::runtime_error("unknown model " + name +
                             "; available: band-power, prony, risk, voltage");
}

[[noreturn]] void follow(const Args& a, const Model& model, Store& store) {
    std::int64_t max_gap_us = to_i64(a.max_gap_s * 1e6);
    std::int64_t span = wrapping_add(
        wrapping_add(static_cast<std::int64_t>(a.window_s) * 1'000'000, max_gap_us), 1'000'000);
    std::string confirmed = std::string(model.name()) + "-confirmed";
    std::map<std::string, Live> live;
    const auto period = std::chrono::seconds(a.step_s);
    auto next = std::chrono::steady_clock::now();
    std::fprintf(stderr, "engine: following live sensors, model %.*s, window %u s, step %u s\n",
                 static_cast<int>(model.name().size()), model.name().data(), a.window_s, a.step_s);
    for (;;) {
        std::this_thread::sleep_until(next);
        next = std::max(next, std::chrono::steady_clock::now()) + period;
        auto sensors = store.live_sensors();
        std::erase_if(live, [&sensors](const auto& entry) {
            return std::none_of(sensors.begin(), sensors.end(),
                                [&entry](const auto& s) { return s.first == entry.first; });
        });
        std::vector<std::string> round;
        for (const auto& [id, rate_hz] : sensors) {
            Live& l = live[id];
            std::vector<Sample> fresh;
            if (auto t = l.buffer.last_us()) {
                fresh = store.samples_after(id, *t);
            } else if (auto latest = store.latest_us(id)) {
                fresh = store.samples(id, wrapping_sub(*latest, span), *latest);
            } else {
                continue;
            }
            l.buffer.extend(fresh);
            auto last = l.buffer.last_us();
            if (!last) continue;
            l.buffer.trim(wrapping_sub(*last, span));
            std::int64_t end = window_end(*last);
            if (l.scored_us && *l.scored_us >= end) continue;
            Cutter cutter{a.window_s, rate_hz, max_gap_us};
            auto cut = cutter.cut(id, l.buffer.samples(), end);
            if (auto* w = std::get_if<Window>(&cut)) {
                Assessment r = model.assess(*w);
                store.write_score(id, model.name(), a.window_s, end, r);
                l.scored_us = end;
                l.skip.clear();
                l.last = Scored{id, end, std::move(r)};
                round.push_back(id);
            } else {
                std::string skip = std::get<Skip>(cut).to_string();
                if (skip != l.skip) {
                    std::fprintf(stderr, "engine: %s %s skip %s\n", id.c_str(), utc(end).c_str(),
                                 skip.c_str());
                    l.skip = std::move(skip);
                }
            }
        }
        std::vector<const Scored*> latest;
        for (const auto& [id, l] : live) {
            if (l.last) latest.push_back(&*l.last);
        }
        for (const Scored& c : confirm(latest, round, CONFIRM_WITHIN_US)) {
            store.write_score(c.source, confirmed, a.window_s, c.end_us, c.assessment);
        }
    }
}

int run(const Args& a) {
    if (a.window_s < MIN_WINDOW_S || a.window_s > MAX_WINDOW_S) {
        throw std::runtime_error("--window-s must be " + std::to_string(MIN_WINDOW_S) + " to " +
                                 std::to_string(MAX_WINDOW_S));
    }
    if (a.step_s == 0) throw std::runtime_error("--step-s must be positive");
    if (!(std::isfinite(a.max_gap_s) && a.max_gap_s > 0.0)) {
        throw std::runtime_error("--max-gap-s must be positive");
    }
    std::unique_ptr<Model> model = make_model(a.model);
    Store store = Store::connect(a.db);
    if (a.follow) follow(a, *model, store);
    if (!a.source || !a.from || !a.to) {
        throw std::runtime_error("--source, --from and --to are needed without --follow");
    }
    const std::string& source = *a.source;
    std::int64_t from = store.to_us(*a.from);
    std::int64_t to = store.to_us(*a.to);
    Cutter cutter{a.window_s, store.rate_hz(source), to_i64(a.max_gap_s * 1e6)};
    std::int64_t span =
        wrapping_add(static_cast<std::int64_t>(a.window_s) * 1'000'000, cutter.max_gap_us);
    std::vector<Sample> samples =
        store.samples(source, wrapping_sub(from, span), wrapping_add(to, cutter.max_gap_us));
    std::fprintf(stderr, "engine: %s %zu samples at %s Hz, model %.*s, window %u s, step %u s\n",
                 source.c_str(), samples.size(), foreshock::display_number(cutter.rate_hz).c_str(),
                 static_cast<int>(model->name().size()), model->name().data(), a.window_s,
                 a.step_s);
    std::uint64_t scored = 0;
    std::uint64_t skipped = 0;
    std::int64_t end = from;
    while (end <= to) {
        std::int64_t lo_t = wrapping_sub(end, span);
        std::int64_t hi_t = wrapping_add(end, cutter.max_gap_us);
        auto lo = std::partition_point(samples.begin(), samples.end(),
                                       [lo_t](const Sample& s) { return s.t_us < lo_t; });
        auto hi = std::partition_point(samples.begin(), samples.end(),
                                       [hi_t](const Sample& s) { return s.t_us <= hi_t; });
        auto cut = cutter.cut(source, std::span<const Sample>(lo, hi), end);
        if (auto* w = std::get_if<Window>(&cut)) {
            Assessment r = model->assess(*w);
            store.write_score(source, model->name(), a.window_s, end, r);
            std::printf("%s  %s  %s\n", utc(end).c_str(), fixed(r.score, 1, 5).c_str(),
                        r.reason.c_str());
            ++scored;
        } else {
            std::printf("%s  skip   %s\n", utc(end).c_str(),
                        std::get<Skip>(cut).to_string().c_str());
            ++skipped;
        }
        end = wrapping_add(end, static_cast<std::int64_t>(a.step_s) * 1'000'000);
    }
    std::fprintf(stderr, "engine: %llu window(s) scored, %llu skipped\n",
                 static_cast<unsigned long long>(scored), static_cast<unsigned long long>(skipped));
    return 0;
}

int cli(int argc, char** argv) {
    CLI::App app{
        "Scores sliding windows of one source, or with --follow of every live sensor, and writes "
        "them to the scores table"};
    Args a;
    auto* source = app.add_option("--source", a.source);
    auto* from = app.add_option("--from", a.from, "first window end, e.g. 2025-04-28T10:00Z");
    auto* to = app.add_option("--to", a.to, "last window end");
    app.add_flag("--follow", a.follow,
                 "keep running: every --step-s, score the newest window of every live sensor")
        ->excludes(source)
        ->excludes(from)
        ->excludes(to);
    app.add_option("--window-s", a.window_s)->capture_default_str();
    app.add_option("--step-s", a.step_s)->capture_default_str();
    app.add_option("--max-gap-s", a.max_gap_s)->capture_default_str();
    app.add_option("--model", a.model)->capture_default_str();
    app.add_option("--db", a.db)->envname("FORESHOCK_DB");
    CLI11_PARSE(app, argc, argv);
    if (!a.follow && (!a.source || !a.from || !a.to)) {
        std::fputs("error: the following required arguments were not provided:\n", stderr);
        if (!a.source) std::fputs("  --source <SOURCE>\n", stderr);
        if (!a.from) std::fputs("  --from <FROM>\n", stderr);
        if (!a.to) std::fputs("  --to <TO>\n", stderr);
        std::fputs("\nFor more information, try '--help'.\n", stderr);
        return 2;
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
