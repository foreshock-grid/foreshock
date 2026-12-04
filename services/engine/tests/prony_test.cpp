#include "prony.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>
#include <vector>

#include "num.hpp"

namespace {

using namespace engine;

constexpr double PI = std::numbers::pi;

struct Lcg {
    std::uint64_t state;

    double uniform() {
        state = state * 6'364'136'223'846'793'005ULL + 1'442'695'040'888'963'407ULL;
        return (static_cast<double>(state >> 11) + 0.5) / static_cast<double>(1ULL << 53);
    }

    double gauss() {
        double a = uniform();
        double b = uniform();
        return std::sqrt(-2.0 * std::log(a)) * std::cos(2.0 * PI * b);
    }
};

std::vector<double> ringing(double hz, double damping, double rate, double secs,
                            std::uint64_t seed) {
    double w = 2.0 * PI * hz;
    double dt = 1.0 / rate;
    double r = std::exp(-damping * w * dt);
    double th = w * std::sqrt(1.0 - damping * damping) * dt;
    double a1 = 2.0 * r * std::cos(th);
    double a2 = -r * r;
    Lcg rng{seed};
    auto n = static_cast<std::size_t>(secs * rate);
    std::vector<double> x(n, 0.0);
    for (std::size_t i = 2; i < n; ++i) {
        x[i] = a1 * x[i - 1] + a2 * x[i - 2] + 1e-3 * rng.gauss();
    }
    std::vector<double> out;
    out.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        out.push_back(50.0 + 2e-6 * static_cast<double>(i) * dt + x[i] + 1e-4 * rng.gauss());
    }
    return out;
}

Window window(double rate_hz, std::vector<double> hz) {
    return Window{"x", 0, 600, rate_hz, std::move(hz), std::nullopt};
}

TEST(Prony, FindsRootsOfAKnownPolynomial) {
    std::vector<double> coef{1.0, -6.0, 11.0, -6.0};
    auto z = roots(coef);
    std::vector<double> re;
    re.reserve(z.size());
    for (const Complex& c : z) re.push_back(c.re);
    std::sort(re.begin(), re.end(), [](double x, double y) { return total_cmp(x, y) < 0; });
    std::vector<double> want{1.0, 2.0, 3.0};
    for (std::size_t i = 0; i < want.size(); ++i) {
        EXPECT_LT(std::fabs(re[i] - want[i]), 1e-9) << re[i];
    }
}

TEST(Prony, RecoversFrequencyAndDampingAt1Hz) {
    for (auto [hz, damping] :
         {std::pair{0.217, 0.01}, std::pair{0.217, 0.03}, std::pair{0.35, 0.05}}) {
        std::vector<std::pair<double, double>> got;
        for (std::uint64_t seed = 1; seed <= 9; ++seed) {
            Assessment a = Prony{}.assess(window(1.0, ringing(hz, damping, 1.0, 600.0, seed)));
            if (a.modes.empty()) {
                got.emplace_back(0.0, 1.0);
            } else {
                got.emplace_back(a.modes.front().hz, a.modes.front().damping);
            }
        }
        std::stable_sort(got.begin(), got.end(), [](const auto& x, const auto& y) {
            return total_cmp(x.second, y.second) < 0;
        });
        auto [f, d] = got[got.size() / 2];
        EXPECT_LT(std::fabs(f - hz), 0.01) << hz << " " << damping;
        EXPECT_LT(std::fabs(d - damping), 0.01) << hz << " " << damping;
    }
}

TEST(Prony, SeesAModeAboveHalfAHertzAt50Hz) {
    auto x = ringing(0.63, 0.02, 50.0, 600.0, 11);
    Assessment a = Prony{}.assess(window(50.0, std::move(x)));
    ASSERT_FALSE(a.modes.empty()) << a.reason;
    const Mode& top = a.modes[0];
    EXPECT_LT(std::fabs(top.hz - 0.63), 0.02) << a.reason;
    EXPECT_LT(std::fabs(top.damping - 0.02), 0.015) << a.reason;
}

TEST(Prony, LowerDampingScoresHigher) {
    Prony m;
    Assessment weak = m.assess(window(1.0, ringing(0.217, 0.01, 1.0, 600.0, 3)));
    Assessment strong = m.assess(window(1.0, ringing(0.217, 0.04, 1.0, 600.0, 3)));
    EXPECT_GT(weak.score, strong.score) << weak.reason << " vs " << strong.reason;
}

TEST(Prony, KurtosisTellsASineThatSwitchesOnFromARandomSwing) {
    Lcg rng{5};
    std::vector<double> sine;
    for (std::size_t i = 0; i < 1200; ++i) {
        double t = static_cast<double>(i) / 2.0;
        double on = i >= 600 ? 1.0 : 0.0;
        sine.push_back(50.0 + on * 5e-3 * std::sin(2.0 * PI * 0.63 * t) + 1e-3 * rng.gauss());
    }
    EXPECT_LT(band_kurtosis(sine, 0.63, 2.0, 0.05, 0.3), 1.7);
    auto swing = decimate(ringing(0.217, 0.02, 10.0, 7200.0, 9), 5);
    EXPECT_GT(band_kurtosis(swing, 0.217, 2.0, 0.05, 0.3), 1.9);
}

TEST(Prony, NamesAForcedOscillationInTheReason) {
    std::vector<double> sine;
    for (std::size_t i = 0; i < 6000; ++i) {
        double t = static_cast<double>(i) / 10.0;
        sine.push_back(50.0 + 5e-3 * std::sin(2.0 * PI * 0.63 * t));
    }
    Assessment a = Prony{}.assess(window(10.0, std::move(sine)));
    EXPECT_NE(a.reason.find("looks forced"), std::string::npos) << a.reason;
}

}
