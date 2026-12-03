#include "evaluate.hpp"

#include <algorithm>

#include "num.hpp"

namespace engine {

std::optional<Label> parse_label(std::string_view label) {
    if (label == "instability") return Label::Instability;
    if (label == "normal") return Label::Normal;
    return std::nullopt;
}

std::optional<double> Summary::false_alarms_per_month() const {
    if (!(normal_s > 0.0)) return std::nullopt;
    return static_cast<double>(false_alarms) * MONTH_S / normal_s;
}

std::vector<std::int64_t> onsets(std::span<const Point> points, float threshold) {
    std::vector<std::int64_t> out;
    bool above = false;
    for (const Point& p : points) {
        bool now = p.score >= threshold;
        if (now && !above) out.push_back(p.t_us);
        above = now;
    }
    return out;
}

std::int64_t covered_us(std::span<const Point> points, std::int64_t window_us,
                        std::int64_t starts_us, std::int64_t ends_us) {
    std::int64_t total = 0;
    std::int64_t reached = starts_us;
    for (const Point& p : points) {
        std::int64_t lo = std::max(p.t_us - window_us, reached);
        std::int64_t hi = std::min(p.t_us, ends_us);
        if (hi > lo) {
            total += hi - lo;
            reached = hi;
        }
    }
    return total;
}

Outcome assess(const Case& c, float threshold) {
    if (c.label == Label::Instability) {
        std::vector<Point> before_end;
        for (const Point& p : c.points) {
            if (p.t_us < c.ends_us) before_end.push_back(p);
        }
        std::vector<std::int64_t> on = onsets(before_end, threshold);
        InstabilityOutcome o;
        if (!on.empty()) {
            o.first_alarm_us = on.front();
            o.lead_s = static_cast<double>(c.ends_us - on.front()) / 1e6;
            o.at_start = !before_end.empty() && on.front() == before_end.front().t_us;
        }
        return o;
    }
    return NormalOutcome{
        onsets(c.points, threshold).size(),
        static_cast<double>(covered_us(c.points, c.window_us, c.starts_us, c.ends_us)) / 1e6};
}

Summary summarise(std::span<const Case> cases, float threshold) {
    Summary s{threshold, 0, 0, std::nullopt, 0, 0.0};
    std::vector<double> leads;
    for (const Case& c : cases) {
        Outcome o = assess(c, threshold);
        if (const auto* i = std::get_if<InstabilityOutcome>(&o)) {
            s.instability += 1;
            if (i->lead_s) {
                s.detected += 1;
                leads.push_back(*i->lead_s);
            }
        } else {
            const auto& n = std::get<NormalOutcome>(o);
            s.false_alarms += n.alarms;
            s.normal_s += n.scored_s;
        }
    }
    s.median_lead_s = median(leads);
    return s;
}

std::optional<double> median(std::span<double> v) {
    if (v.empty()) return std::nullopt;
    std::sort(v.begin(), v.end(), [](double a, double b) { return total_cmp(a, b) < 0; });
    std::size_t n = v.size();
    if (n % 2 == 1) return v[n / 2];
    return (v[n / 2 - 1] + v[n / 2]) / 2.0;
}

}
