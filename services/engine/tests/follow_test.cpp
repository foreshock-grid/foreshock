#include "follow.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

using namespace engine;

Sample sample(std::int64_t t_us) { return Sample{t_us, 50.0, std::nullopt}; }

Scored scored_at(const char* source, float score, std::int64_t end_us) {
    return Scored{source, end_us, Assessment{score, "r", {}}};
}

Scored scored(const char* source, float score) { return scored_at(source, score, 500'000'000); }

std::vector<const Scored*> refs(const std::vector<Scored>& s) {
    std::vector<const Scored*> out;
    out.reserve(s.size());
    for (const Scored& x : s) out.push_back(&x);
    return out;
}

TEST(Follow, BufferKeepsOnlyNewSamplesInOrder) {
    Buffer b;
    b.extend({sample(1), sample(2), sample(3)});
    b.extend({sample(2), sample(3), sample(4)});
    EXPECT_EQ(b.samples().size(), 4U);
    b.trim(3);
    EXPECT_EQ(b.samples()[0].t_us, 3);
    EXPECT_EQ(b.last_us(), 4);
}

TEST(Follow, WindowEndsOnAWholeSecond) {
    EXPECT_EQ(window_end(1'764'331'207'250'000), 1'764'331'207'000'000);
    EXPECT_EQ(window_end(3'000'000), 3'000'000);
}

TEST(Follow, ASensorIsHeldToTheHighestOtherSensor) {
    std::vector<Scored> s{scored("fs-001", 80.0F), scored("fs-002", 30.0F),
                          scored("fs-003", 50.0F)};
    std::vector<std::string> round{"fs-001", "fs-002", "fs-003"};
    auto c = confirm(refs(s), round, 60'000'000);
    EXPECT_EQ(c[0].assessment.score, 50.0F);
    EXPECT_TRUE(c[0].assessment.reason.starts_with("held to 50 by fs-003"));
    EXPECT_EQ(c[1].assessment.score, 30.0F);
    EXPECT_TRUE(c[1].assessment.reason.starts_with("confirmed by fs-001 (80)"));
    EXPECT_EQ(c[2].assessment.score, 50.0F);
}

TEST(Follow, ASingleSensorKeepsItsScore) {
    std::vector<Scored> s{scored("fs-001", 70.0F)};
    std::vector<std::string> round{"fs-001"};
    auto c = confirm(refs(s), round, 60'000'000);
    EXPECT_EQ(c[0].assessment.score, 70.0F);
    EXPECT_TRUE(c[0].assessment.reason.starts_with("no other sensor"));
}

TEST(Follow, ASkippedSensorStillConfirmsWithItsLastRecentScore) {
    std::vector<Scored> s{scored("fs-001", 80.0F), scored_at("fs-002", 20.0F, 470'000'000),
                          scored_at("fs-003", 90.0F, 300'000'000)};
    std::vector<std::string> round{"fs-001"};
    auto c = confirm(refs(s), round, 60'000'000);
    EXPECT_EQ(c.size(), 1U);
    EXPECT_EQ(c[0].assessment.score, 20.0F);
    EXPECT_TRUE(c[0].assessment.reason.starts_with("held to 20 by fs-002"));
}

}
