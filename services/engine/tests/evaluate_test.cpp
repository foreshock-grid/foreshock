#include "evaluate.hpp"

#include <gtest/gtest.h>

#include <array>
#include <vector>

namespace {

using namespace engine;

constexpr std::int64_t MIN = 60'000'000;

std::vector<Point> points(const std::vector<float>& scores) {
    std::vector<Point> out;
    for (std::size_t i = 0; i < scores.size(); ++i) {
        out.push_back(Point{static_cast<std::int64_t>(i) * 5 * MIN, scores[i]});
    }
    return out;
}

Case make_case(Label label, const std::vector<float>& scores, std::int64_t ends_us) {
    return Case{"e", "s", label, 0, ends_us, 5 * MIN, points(scores)};
}

TEST(Evaluate, CountsRisingEdgesOnly) {
    auto p = points({10.0F, 60.0F, 70.0F, 20.0F, 50.0F, 55.0F, 10.0F});
    EXPECT_EQ(onsets(p, 50.0F), (std::vector<std::int64_t>{5 * MIN, 20 * MIN}));
    EXPECT_EQ(onsets(points({60.0F, 60.0F}), 50.0F), (std::vector<std::int64_t>{0}));
    EXPECT_TRUE(onsets(p, 80.0F).empty());
}

TEST(Evaluate, LeadIsFromFirstAlarmToEventEnd) {
    Case c = make_case(Label::Instability, {10.0F, 20.0F, 58.0F, 15.0F}, 18 * MIN);
    EXPECT_EQ(assess(c, 50.0F), Outcome(InstabilityOutcome{10 * MIN, 480.0, false}));
    EXPECT_EQ(assess(c, 60.0F), Outcome(InstabilityOutcome{std::nullopt, std::nullopt, false}));
}

TEST(Evaluate, AlarmAtTheEventEndIsAMiss) {
    Case c = make_case(Label::Instability, {10.0F, 60.0F}, 5 * MIN);
    EXPECT_EQ(assess(c, 50.0F), Outcome(InstabilityOutcome{std::nullopt, std::nullopt, false}));
}

TEST(Evaluate, FlagsAnAlarmAlreadyRaisedAtTheStart) {
    Case c = make_case(Label::Instability, {60.0F, 10.0F}, 20 * MIN);
    Outcome o = assess(c, 50.0F);
    const auto* i = std::get_if<InstabilityOutcome>(&o);
    ASSERT_NE(i, nullptr);
    EXPECT_TRUE(i->at_start);
    EXPECT_EQ(i->lead_s, 1200.0);
}

TEST(Evaluate, CoveredTimeSkipsGapsAndClipsToTheEvent) {
    std::array<Point, 4> p{};
    std::array<std::int64_t, 4> m{0, 5, 10, 60};
    for (std::size_t i = 0; i < p.size(); ++i) p.at(i) = Point{m.at(i) * MIN, 0.0F};
    EXPECT_EQ(covered_us(p, 10 * MIN, 0, 60 * MIN), 20 * MIN);
    EXPECT_EQ(covered_us(p, 10 * MIN, 0, 55 * MIN), 15 * MIN);
    EXPECT_EQ(covered_us(std::span(p).first(1), 10 * MIN, -30 * MIN, 0), 10 * MIN);
}

TEST(Evaluate, FalseAlarmsPerMonthOfScoredTime) {
    std::vector<Case> cases{make_case(Label::Normal, {60.0F, 10.0F, 60.0F, 10.0F}, 15 * MIN),
                            make_case(Label::Instability, {10.0F}, 10 * MIN),
                            make_case(Label::Instability, {10.0F, 60.0F}, 15 * MIN)};
    Summary s = summarise(cases, 50.0F);
    EXPECT_EQ(s.detected, 1U);
    EXPECT_EQ(s.instability, 2U);
    EXPECT_EQ(s.median_lead_s, 600.0);
    EXPECT_EQ(s.false_alarms, 2U);
    EXPECT_EQ(s.normal_s, 900.0);
    EXPECT_EQ(s.false_alarms_per_month(), 2.0 * MONTH_S / 900.0);
}

TEST(Evaluate, NoNormalTimeHasNoRate) {
    std::vector<Case> cases{make_case(Label::Normal, {60.0F}, 0)};
    Summary s = summarise(cases, 50.0F);
    EXPECT_EQ(s.false_alarms, 1U);
    EXPECT_EQ(s.false_alarms_per_month(), std::nullopt);
}

TEST(Evaluate, MedianOfEvenCount) {
    std::vector<double> v{4.0, 1.0, 3.0, 2.0};
    EXPECT_EQ(median(v), 2.5);
    std::vector<double> none;
    EXPECT_EQ(median(none), std::nullopt);
}

}
