#include "db.hpp"

#include <gtest/gtest.h>

namespace {

using namespace api;

TEST(Db, BucketsAreWholeSamples) {
    EXPECT_EQ(bucket_us(0, 3'600'000'000, 1.0, 4000), 1'000'000);
    EXPECT_EQ(bucket_us(0, 3'600'000'000, 1.0, 1000), 4'000'000);
    EXPECT_EQ(bucket_us(0, 60'000'000, 50.0, 5000), 20'000);
    EXPECT_EQ(bucket_us(0, 60'000'000, 50.0, 1000), 60'000);
    EXPECT_EQ(bucket_us(0, 0, 1.0, 0), 1'000'000);
}

TEST(Db, BucketsNeverCrashOnExtremes) {
    EXPECT_GE(bucket_us(0, 1, 1e-30, 4'000'000'000U), 1);
    EXPECT_EQ(bucket_us(0, 1'000'000, 1e30, 1), 1'000'000);
    EXPECT_GE(bucket_us(INT64_MIN, INT64_MAX, 1.0, 1), 1);
}

}
