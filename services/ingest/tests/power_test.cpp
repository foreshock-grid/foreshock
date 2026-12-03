#include "power.hpp"

#include <gtest/gtest.h>

#include <limits>

namespace {

using namespace ingest;

Cycles numbered(std::uint32_t seq, std::vector<std::int64_t> t_us, std::vector<float> vrms) {
    std::size_t n = t_us.size();
    return Cycles{seq, std::move(t_us), std::vector<double>(n, 50.0), std::move(vrms),
                  std::vector<std::uint8_t>(n, 0)};
}

Cycles batch(std::vector<std::int64_t> t_us, std::vector<float> vrms) {
    return numbered(1, std::move(t_us), std::move(vrms));
}

TEST(Power, AGapLongerThanTenSecondsIsAnInterruption) {
    Watch w;
    w.seed(1'000'000, std::nullopt);
    auto e = w.feed(batch({2'000'000, 15'000'000}, {230.0F, 230.0F}));
    EXPECT_EQ(e, (std::vector<PowerEvent>{
                     {Kind::Interruption, 2'000'000, 15'000'000, std::nullopt, std::nullopt}}));
    EXPECT_TRUE(w.feed(batch({16'000'000}, {230.0F})).empty());
}

TEST(Power, TheGapToTheStoredDataCountsAfterARestart) {
    Watch w;
    w.seed(0, std::nullopt);
    auto e = w.feed(batch({60'000'000}, {230.0F}));
    ASSERT_EQ(e.size(), 1U);
    EXPECT_EQ(e[0].kind, Kind::Interruption);
    EXPECT_EQ(e[0].starts_us, 0);
    EXPECT_EQ(e[0].ends_us, 60'000'000);
}

TEST(Power, ARedeliveredBatchAddsNothing) {
    Watch w;
    w.seed(std::nullopt, std::nullopt);
    auto b = batch({1'000'000, 30'000'000}, {230.0F, 230.0F});
    EXPECT_EQ(w.feed(b).size(), 1U);
    EXPECT_TRUE(w.feed(b).empty());
}

TEST(Power, VoltageOutsideTheLimitsForASecondIsAnEventWithTheWorstValue) {
    Watch w;
    w.seed(std::nullopt, std::nullopt);
    std::vector<std::int64_t> t;
    std::vector<float> v(80, 230.0F);
    for (std::int64_t i = 0; i < 80; ++i) t.push_back(i * 20'000);
    for (std::size_t i = 10; i < 70; ++i) v[i] = i == 40 ? 190.0F : 200.0F;
    auto e = w.feed(batch(t, v));
    EXPECT_EQ(e,
              (std::vector<PowerEvent>{{Kind::Voltage, 200'000, 1'400'000, 190.0F, std::nullopt}}));
}

TEST(Power, AShortExcursionIsIgnored) {
    Watch w;
    w.seed(std::nullopt, std::nullopt);
    EXPECT_TRUE(
        w.feed(batch({0, 20'000, 40'000, 60'000}, {230.0F, 260.0F, 260.0F, 230.0F})).empty());
}

TEST(Power, AnExcursionContinuesAcrossBatches) {
    Watch w;
    w.seed(std::nullopt, std::nullopt);
    EXPECT_TRUE(w.feed(batch({0, 1'000'000}, {230.0F, 255.0F})).empty());
    auto e = w.feed(batch({2'000'000, 3'000'000}, {258.0F, 231.0F}));
    ASSERT_EQ(e.size(), 1U);
    EXPECT_EQ(e[0].value, 258.0F);
    EXPECT_EQ(e[0].starts_us, 1'000'000);
    EXPECT_EQ(e[0].ends_us, 3'000'000);
}

TEST(Power, ASensorThatRestartedLostPower) {
    Watch w;
    w.seed(0, 41U);
    auto e = w.feed(numbered(0, {60'000'000, 80'000'000}, {230.0F, 230.0F}));
    ASSERT_EQ(e.size(), 2U);
    EXPECT_EQ(e[0].cause, Cause::Power);
    EXPECT_EQ(e[1].cause, std::nullopt);
    EXPECT_EQ(w.last_seq(), 0U);
    e = w.feed(numbered(0, {120'000'000}, {230.0F}));
    ASSERT_EQ(e.size(), 1U);
    EXPECT_EQ(e[0].cause, Cause::Power);
}

TEST(Power, ASensorThatKeptCountingLostTheConnection) {
    Watch w;
    w.seed(0, std::numeric_limits<std::uint32_t>::max());
    auto e = w.feed(numbered(30, {60'000'000}, {230.0F}));
    ASSERT_EQ(e.size(), 1U);
    EXPECT_EQ(e[0].cause, Cause::Connection);
    EXPECT_TRUE(w.feed(numbered(29, {60'000'000}, {230.0F})).empty());
    EXPECT_EQ(w.last_seq(), 30U);
}

}
