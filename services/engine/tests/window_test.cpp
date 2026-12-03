#include "window.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <vector>

namespace {

using namespace engine;

Sample s(std::int64_t t_s, double hz) { return Sample{t_s * 1'000'000, hz, std::nullopt}; }

Cutter cutter() { return Cutter{4, 1.0, 2'000'000}; }

std::variant<Window, Skip> skip(SkipKind kind, std::int64_t after_us) {
    return Skip{kind, after_us};
}

TEST(Window, GridEndsAtWindowEnd) {
    Cutter c{1, 4.0, 1};
    EXPECT_EQ(c.grid(1'000'000), (std::vector<std::int64_t>{250'000, 500'000, 750'000, 1'000'000}));
}

TEST(Window, RegularSamplesPassThrough) {
    std::vector<Sample> v;
    for (std::int64_t t = 0; t < 10; ++t) v.push_back(s(t, 50.0 + static_cast<double>(t)));
    auto w = std::get<Window>(cutter().cut("x", v, 6'000'000));
    EXPECT_EQ(w.hz, (std::vector<double>{53.0, 54.0, 55.0, 56.0}));
    EXPECT_EQ(w.vrms, std::nullopt);
}

TEST(Window, ShortGapsAreInterpolated) {
    std::array v{s(0, 50.0), s(2, 50.2), s(4, 50.0), s(5, 49.9)};
    auto w = std::get<Window>(cutter().cut("x", v, 4'000'000));
    EXPECT_EQ(w.hz.size(), 4U);
    EXPECT_LT(std::fabs(w.hz[0] - 50.1), 1e-9);
    EXPECT_LT(std::fabs(w.hz[2] - 50.1), 1e-9);
}

TEST(Window, LongGapsAndUncoveredEndsSkipTheWindow) {
    std::array v{s(0, 50.0), s(1, 50.0), s(5, 50.0), s(6, 50.0)};
    EXPECT_EQ(cutter().cut("x", v, 6'000'000), skip(SkipKind::Gap, 1'000'000));
    std::vector<Sample> u;
    for (std::int64_t t = 2; t < 10; ++t) u.push_back(s(t, 50.0));
    EXPECT_EQ(cutter().cut("x", u, 4'000'000), skip(SkipKind::Uncovered, 0));
    EXPECT_EQ(cutter().cut("x", u, 10'000'000), skip(SkipKind::Uncovered, 0));
}

TEST(Window, MissingFrequencyCountsAsGap) {
    std::vector<Sample> v;
    for (std::int64_t t = 0; t < 8; ++t) v.push_back(s(t, 50.0));
    for (std::size_t i = 2; i < 6; ++i) v[i].hz = std::nullopt;
    EXPECT_EQ(cutter().cut("x", v, 7'000'000), skip(SkipKind::Gap, 1'000'000));
}

TEST(Window, IrregularSensorCyclesResample) {
    std::vector<Sample> v;
    for (std::int64_t k = 0; k < 300; ++k) {
        v.push_back(Sample{k * 20'000 + (k % 2 == 0 ? 300 : -300), 50.0, 230.0F});
    }
    Cutter c{5, 50.0, 2'000'000};
    auto w = std::get<Window>(c.cut("fs-001", v, 5'500'000));
    EXPECT_EQ(w.hz.size(), 250U);
    for (double h : w.hz) EXPECT_LT(std::fabs(h - 50.0), 1e-12);
    EXPECT_EQ(w.vrms.value_or(std::vector<double>{}).size(), 250U);
}

}
