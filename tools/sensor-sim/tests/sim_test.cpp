#include "sim.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <string>

namespace {

using namespace sensor_sim;

Series flat(std::size_t n, const std::function<double(double)>& f) {
    Series s;
    s.t0 = 1'745'830'800.0;
    s.step = 1.0;
    for (std::size_t i = 0; i < n; ++i) s.hz.push_back(f(static_cast<double>(i)));
    return s;
}

Settings quiet() {
    Settings s;
    s.noise_hz = 0.0;
    s.vrms = 230.0;
    s.vrms_noise = 0.0;
    s.seed = 1;
    return s;
}

std::int64_t second(std::int64_t t_us) {
    return t_us >= 0 ? t_us / 1'000'000 : -((-t_us + 999'999) / 1'000'000);
}

template <typename T>
T ok(Parsed<T> p) {
    EXPECT_TRUE(std::holds_alternative<T>(p));
    return std::get<T>(std::move(p));
}

template <typename T>
bool failed(const Parsed<T>& p) {
    return std::holds_alternative<std::string>(p);
}

TEST(SensorSim, PerSecondAveragesEachSecondAndDampsFastOscillations) {
    auto cs = cycles(flat(400, [](double) { return 50.0; }), quiet());
    for (Cycle& c : cs) {
        double t = static_cast<double>(c.t_us) / 1e6;
        c.hz = 50.0 + 0.01 * std::sin(2.0 * std::numbers::pi * 0.63 * t);
    }
    auto avg = per_second(cs);
    EXPECT_GE(avg.size(), 398U);
    EXPECT_LE(avg.size(), 400U);
    for (std::size_t i = 1; i < avg.size(); ++i)
        EXPECT_EQ(avg[i].t_us - avg[i - 1].t_us, 1'000'000);
    double peak = 0.0;
    for (const Cycle& c : avg) peak = std::max(peak, std::fabs(c.hz - 50.0));
    EXPECT_GT(peak, 0.003);
    EXPECT_LT(peak, 0.006);
    EXPECT_LT(std::fabs(static_cast<double>(avg.at(10).vrms) - 230.0), 1e-3);
}

TEST(SensorSim, SummaryAveragesCalmSecondsAndKeepsCyclesAroundATrigger) {
    auto cs = cycles(flat(300, [](double) { return 50.0; }), quiet());
    std::int64_t t0 = second(cs.at(0).t_us);
    for (Cycle& c : cs) {
        if (second(c.t_us) == t0 + 100) c.hz = 49.85;
    }
    auto s = summary(cs, 10, 60);
    for (std::size_t i = 1; i < s.size(); ++i) EXPECT_GT(s[i].t_us, s[i - 1].t_us);
    std::vector<std::int64_t> raw;
    for (const Cycle& c : s) {
        if (c.q == 0) raw.push_back(second(c.t_us) - t0);
    }
    ASSERT_FALSE(raw.empty());
    EXPECT_EQ(raw.front(), 90);
    EXPECT_EQ(raw.back(), 160);
    auto averaged = static_cast<std::size_t>(
        std::count_if(s.begin(), s.end(), [](const Cycle& c) { return c.q == AVERAGED; }));
    EXPECT_GE(averaged, 226U);
    EXPECT_LE(averaged, 230U);
    EXPECT_EQ(s.size(), averaged + raw.size());
    EXPECT_LT(s.size() * 3, cs.size());
    EXPECT_EQ(batches(std::span(s).first(std::min<std::size_t>(averaged, 50)), 5).size(), 10U);
}

TEST(SensorSim, VoltageRampRisesLinearlyThenHolds) {
    Ramp r = ok(Ramp::parse("253:100:110"));
    EXPECT_EQ(r.level(230.0, 90.0), 230.0);
    EXPECT_LT(std::fabs(r.level(230.0, 105.0) - 241.5), 1e-9);
    EXPECT_EQ(r.level(230.0, 200.0), 253.0);
    EXPECT_TRUE(failed(Ramp::parse("253:110:100")));
    EXPECT_TRUE(failed(Ramp::parse("253:100")));
    std::string csv = "unix_seconds,hz\n";
    for (int i = 0; i < 30; ++i) csv += std::to_string(100 + i) + ",50.0\n";
    Series series = ok(Series::from_csv(csv));
    Settings settings = quiet();
    settings.ramp = r;
    auto c = cycles(series, settings);
    EXPECT_LT(std::fabs(static_cast<double>(c.front().vrms) - 230.0), 0.1);
    EXPECT_LT(std::fabs(static_cast<double>(c.back().vrms) - 253.0), 1e-3);
}

TEST(SensorSim, ReadsTheFetchToolCsvAndFillsMissingValues) {
    Series s = ok(Series::from_csv("unix_seconds,hz\n100,50.0\n101,\n102,50.02\n"));
    EXPECT_EQ(s.t0, 100.0);
    EXPECT_EQ(s.step, 1.0);
    EXPECT_LT(std::fabs(s.hz.at(1) - 50.01), 1e-12);
    EXPECT_TRUE(failed(Series::from_csv("unix_seconds,hz\n100,50\n102,50\n103,50\n")));
}

TEST(SensorSim, AboutFiftyCyclesPerSecondTrackingTheInput) {
    auto c = cycles(flat(61, [](double t) { return 50.0 + 0.05 * (t / 60.0); }), quiet());
    EXPECT_LT(std::fabs(static_cast<double>(c.size()) - 60.0 * 50.025), 2.0);
    EXPECT_LT(std::fabs(c.back().hz - 50.05), 1e-3);
    for (std::size_t i = 1; i < c.size(); ++i) EXPECT_GT(c[i].t_us, c[i - 1].t_us);
}

TEST(SensorSim, BatchesFollowContractV1) {
    auto c = cycles(flat(4, [](double) { return 50.0; }), quiet());
    auto b = batches(c, 1);
    ASSERT_EQ(b.size(), 3U);
    for (std::size_t i = 0; i < b.size(); ++i) {
        EXPECT_FALSE(b[i].t_us.empty());
        EXPECT_LE(b[i].t_us.size(), MAX_BATCH);
        EXPECT_EQ(b[i].seq, i);
        EXPECT_EQ(b[i].t_us.size(), b[i].hz.size());
        EXPECT_EQ(b[i].hz.size(), b[i].vrms.size());
        EXPECT_EQ(b[i].q.size(), b[i].hz.size());
    }
    std::string json = to_json(b[0]);
    for (const char* k : {"\"seq\":", "\"t_us\":", "\"hz\":", "\"vrms\":", "\"q\":"}) {
        EXPECT_NE(json.find(k), std::string::npos) << k;
    }
}

TEST(SensorSim, InjectedModeAppearsOnlyInItsInterval) {
    Series s = flat(301, [](double) { return 50.0; });
    Injected mode = ok(Injected::parse("0.63:0.02:20:" + std::to_string(s.t0 + 100.0) + ":" +
                                       std::to_string(s.t0 + 200.0)));
    Settings settings = quiet();
    settings.modes = {mode};
    auto c = cycles(s, settings);
    auto spread = [&](double a, double b) {
        double m = 0.0;
        for (const Cycle& x : c) {
            double t = static_cast<double>(x.t_us) / 1e6 - s.t0;
            if (t >= a && t < b) m = std::max(m, std::fabs(x.hz - 50.0));
        }
        return m;
    };
    EXPECT_LT(spread(0.0, 100.0), 1e-6);
    EXPECT_GT(spread(120.0, 200.0), 0.01);
}

TEST(SensorSim, RejectsBadModes) {
    EXPECT_TRUE(failed(Injected::parse("0.63:0.02:20:0")));
    EXPECT_TRUE(failed(Injected::parse("0.63:1.5:20:0:10")));
    EXPECT_TRUE(failed(Injected::parse("0.63:0.02:20:10:0")));
}

TEST(SensorSim, SensorIdsFollowTheTopicRule) {
    EXPECT_TRUE(valid_sensor("fs-sim-001"));
    EXPECT_FALSE(valid_sensor("FS-1"));
    EXPECT_FALSE(valid_sensor(""));
    EXPECT_FALSE(valid_sensor(std::string(33, 'a')));
}

}
