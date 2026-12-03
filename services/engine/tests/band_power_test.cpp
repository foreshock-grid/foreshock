#include "band_power.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <numbers>

namespace {

using namespace engine;

constexpr double PI = std::numbers::pi;

Window window(double rate_hz, const std::function<double(double)>& f) {
    auto n = static_cast<std::size_t>(600.0 * rate_hz);
    Window w{"x", 0, 600, rate_hz, {}, std::nullopt};
    for (std::size_t i = 0; i < n; ++i) w.hz.push_back(f(static_cast<double>(i) / rate_hz));
    return w;
}

double noise(double t) {
    double s = 0.0;
    for (int k = 3; k < 30; ++k) {
        double f = 0.017 * static_cast<double>(k);
        s += 0.002 * std::sin(2.0 * PI * f * t + static_cast<double>(k) * 1.7);
    }
    return s;
}

TEST(BandPower, OscillationInBandScoresHigh) {
    BandPower m;
    auto w = window(1.0, [](double t) {
        return 50.0 + 0.0005 * t + noise(t) + 0.02 * std::sin(2.0 * PI * 0.217 * t);
    });
    Assessment a = m.assess(w);
    EXPECT_GT(a.score, 80.0F) << a.reason;
    EXPECT_NE(a.reason.find("0.217 Hz"), std::string::npos) << a.reason;
}

TEST(BandPower, BandEdgesHoldForEveryWindowLength) {
    BandPower m;
    for (std::uint32_t window_s = 300; window_s <= 1200; ++window_s) {
        auto span = static_cast<double>(window_s);
        auto first = static_cast<std::uint32_t>(std::ceil(m.range.first * span - 1e-9));
        auto last = static_cast<std::uint32_t>(std::floor(m.range.second * span + 1e-9));
        EXPECT_GE(static_cast<double>(first) / span, m.range.first) << window_s;
        EXPECT_LT(static_cast<double>(first - 1) / span, m.range.first) << window_s;
        EXPECT_LE(static_cast<double>(last) / span, m.range.second) << window_s;
        EXPECT_GT(static_cast<double>(last + 1) / span, m.range.second) << window_s;
    }
}

TEST(BandPower, BackgroundScoresLow) {
    BandPower m;
    Assessment a = m.assess(window(1.0, [](double t) { return 50.0 + noise(t); }));
    EXPECT_LT(a.score, 30.0F) << a.reason;
}

TEST(BandPower, SameSignalSameScoreAtAnyRate) {
    BandPower m;
    auto f = [](double t) { return 50.0 + noise(t) + 0.01 * std::sin(2.0 * PI * 0.2 * t); };
    float slow = m.assess(window(1.0, f)).score;
    float fast = m.assess(window(50.0, f)).score;
    EXPECT_LT(std::fabs(slow - fast), 2.0F) << slow << " vs " << fast;
}

}
