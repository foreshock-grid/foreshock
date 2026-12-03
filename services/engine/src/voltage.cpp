#include "voltage.hpp"

#include <algorithm>
#include <cmath>

#include "num.hpp"

namespace engine {

std::optional<double> Voltage::worst_block(std::span<const double> vrms, double rate_hz) const {
    std::size_t n = std::max<std::size_t>(to_usize(std::round(block_s * rate_hz)), 1);
    std::optional<double> worst;
    for (std::size_t start = 0; start < vrms.size(); start += n) {
        auto c = vrms.subspan(start, std::min(n, vrms.size() - start));
        if (c.size() * 2 < n) continue;
        double mean = sum(c) / static_cast<double>(c.size());
        if (!worst || total_cmp(std::fabs(*worst - nominal_v), std::fabs(mean - nominal_v)) <= 0) {
            worst = mean;
        }
    }
    return worst;
}

std::string_view Voltage::name() const { return "voltage"; }

Assessment Voltage::assess(const Window& w) const {
    std::optional<double> worst;
    if (w.vrms) worst = worst_block(*w.vrms, w.rate_hz);
    if (!worst) return Assessment{0.0F, "no voltage in this window", {}};
    double mean = *worst;
    double deviation = (mean - nominal_v) / nominal_v;
    auto score = static_cast<float>(std::clamp(100.0 * std::fabs(deviation) / limit, 0.0, 100.0));
    std::string reason = "furthest " + fixed(block_s, 0) + " s mean voltage " + fixed(mean, 1) +
                         " V (" + fixed(100.0 * deviation, 1, 0, true) + " % of " +
                         fixed(nominal_v, 0) + " V; EN 50160 limit ±" + fixed(100.0 * limit, 0) +
                         " %)";
    return Assessment{score, std::move(reason), {}};
}

}
