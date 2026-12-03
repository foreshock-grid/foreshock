#include "risk.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <vector>

namespace {

using namespace engine;

Assessment part(float score, const char* reason) {
    return Assessment{score, reason, {Mode{0.218, 0.016, 0.001}}};
}

TEST(Risk, WeightsTheTwoIndicators) {
    Assessment r = Risk{}.combine(part(68.8F, "d"), part(13.7F, "b"));
    EXPECT_LT(std::fabs(r.score - 52.27F), 0.01F) << r.score;
    EXPECT_TRUE(r.reason.starts_with("raised mostly by mode damping")) << r.reason;
    EXPECT_EQ(r.modes.size(), 1U);
}

TEST(Risk, BandPowerLeadsWhenDampingIsQuiet) {
    Assessment r = Risk{}.combine(part(0.0F, "d"), part(60.0F, "b"));
    EXPECT_LT(std::fabs(r.score - 18.0F), 0.01F) << r.score;
    EXPECT_TRUE(r.reason.starts_with("raised mostly by band power")) << r.reason;
}

TEST(Risk, VoltageLeadsOnlyWhenItScoresHigher) {
    Risk m;
    Assessment high = m.with_voltage(part(30.0F, "osc"), part(80.0F, "volt"));
    EXPECT_EQ(high.score, 80.0F);
    EXPECT_TRUE(
        high.reason.starts_with("raised mostly by voltage: volt (80); oscillation score 30"))
        << high.reason;
    EXPECT_EQ(high.modes.size(), 1U);
    Assessment low = m.with_voltage(part(30.0F, "osc"), part(10.0F, "volt"));
    EXPECT_EQ(low.score, 30.0F);
    EXPECT_EQ(low.reason, "osc");
}

TEST(Risk, StaysWithin0And100) {
    Risk m;
    m.damping_weight = 2.0F;
    EXPECT_EQ(m.combine(part(100.0F, "d"), part(100.0F, "b")).score, 100.0F);
    EXPECT_EQ(m.combine(part(0.0F, "d"), part(0.0F, "b")).score, 0.0F);
}

TEST(Risk, LightlyDampedOscillationScoresAboveBackground) {
    constexpr double PI = std::numbers::pi;
    auto window = [](std::vector<double> hz) {
        return Window{"x", 0, 600, 1.0, std::move(hz), std::nullopt};
    };
    auto ringing = [](double damping) {
        std::vector<double> out;
        for (int i = 0; i < 600; ++i) {
            auto t = static_cast<double>(i);
            double burst = std::fmod(t, 120.0) * damping;
            out.push_back(50.0 + 0.01 * std::exp(-burst) * std::sin(2.0 * PI * 0.217 * t) +
                          1e-4 * std::sin(2.0 * PI * 0.071 * t + 0.3));
        }
        return out;
    };
    Risk m;
    Assessment weak = m.assess(window(ringing(0.002)));
    Assessment strong = m.assess(window(ringing(0.2)));
    EXPECT_GT(weak.score, strong.score) << weak.reason << " / " << strong.reason;
}

}
