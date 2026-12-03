#include "risk.hpp"

#include <algorithm>

#include "num.hpp"

namespace engine {

Assessment Risk::combine(Assessment damping_part, const Assessment& band_part) const {
    float w = std::clamp(damping_weight, 0.0F, 1.0F);
    float score = std::clamp(w * damping_part.score + (1.0F - w) * band_part.score, 0.0F, 100.0F);
    const char* lead =
        w * damping_part.score >= (1.0F - w) * band_part.score ? "mode damping" : "band power";
    std::string reason = std::string("raised mostly by ") + lead + ": " + damping_part.reason +
                         " (" + fixed(damping_part.score, 0) + ", weight " + fixed(w, 1) + "); " +
                         band_part.reason + " (" + fixed(band_part.score, 0) + ", weight " +
                         fixed(1.0F - w, 1) + ")";
    return Assessment{score, std::move(reason), std::move(damping_part.modes)};
}

Assessment Risk::with_voltage(Assessment oscillation, const Assessment& voltage_part) const {
    if (voltage_part.score <= oscillation.score) return oscillation;
    std::string reason = "raised mostly by voltage: " + voltage_part.reason + " (" +
                         fixed(voltage_part.score, 0) + "); oscillation score " +
                         fixed(oscillation.score, 0) + ": " + oscillation.reason;
    return Assessment{voltage_part.score, std::move(reason), std::move(oscillation.modes)};
}

std::string_view Risk::name() const { return "risk"; }

Assessment Risk::assess(const Window& w) const {
    Assessment oscillation = combine(damping.assess(w), band.assess(w));
    if (w.vrms) return with_voltage(std::move(oscillation), voltage.assess(w));
    return oscillation;
}

}
