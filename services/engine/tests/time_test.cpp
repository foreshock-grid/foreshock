#include "time.hpp"

#include <gtest/gtest.h>

namespace {

TEST(Time, FormatsUtc) {
    EXPECT_EQ(engine::utc(0), "1970-01-01 00:00:00Z");
    EXPECT_EQ(engine::utc(1'745'836'380'000'000), "2025-04-28 10:33:00Z");
    EXPECT_EQ(engine::utc(951'825'600'000'000), "2000-02-29 12:00:00Z");
}

}
