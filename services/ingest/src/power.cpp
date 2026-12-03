#include "power.hpp"

#include <cmath>
#include <limits>

namespace ingest {

std::string_view as_str(Kind k) { return k == Kind::Interruption ? "interruption" : "voltage"; }

std::string_view as_str(Cause c) { return c == Cause::Power ? "power" : "connection"; }

void Watch::seed(std::optional<std::int64_t> last_us, std::optional<std::uint32_t> last_seq) {
    seeded_ = true;
    last_us_ = last_us;
    last_seq_ = last_seq;
}

void Watch::close(std::int64_t ends_us, std::vector<PowerEvent>& out) {
    if (!excursion_.has_value()) return;
    Excursion e = excursion_.value();
    excursion_.reset();
    if (ends_us - e.starts_us >= MIN_EXCURSION_US) {
        out.push_back(PowerEvent{Kind::Voltage, e.starts_us, ends_us, e.worst, std::nullopt});
    }
}

std::vector<PowerEvent> Watch::feed(const Cycles& c) {
    std::vector<PowerEvent> out;
    std::optional<Cause> cause;
    if (last_seq_.has_value()) {
        std::uint32_t d = c.seq - last_seq_.value();
        cause = (d == 0 || d > std::numeric_limits<std::uint32_t>::max() / 2) ? Cause::Power
                                                                              : Cause::Connection;
    }
    bool fresh = false;
    std::size_t n = std::min(c.t_us.size(), c.vrms.size());
    for (std::size_t i = 0; i < n; ++i) {
        std::int64_t t = c.t_us[i];
        float v = c.vrms[i];
        if (last_us_.has_value()) {
            std::int64_t prev = last_us_.value();
            if (t <= prev) continue;
            if (t - prev > GAP_US) {
                close(prev, out);
                out.push_back(PowerEvent{Kind::Interruption, prev, t, std::nullopt, cause});
            }
        }
        if (!fresh) {
            fresh = true;
            cause.reset();
        }
        if (v >= V_LOW && v <= V_HIGH) {
            close(t, out);
        } else {
            if (!excursion_.has_value()) excursion_ = Excursion{t, v};
            Excursion& e = excursion_.value();
            if (std::fabs(v - NOMINAL_V) > std::fabs(e.worst - NOMINAL_V)) e.worst = v;
        }
        last_us_ = t;
    }
    if (fresh) last_seq_ = c.seq;
    return out;
}

}
