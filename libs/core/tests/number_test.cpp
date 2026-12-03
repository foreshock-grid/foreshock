#include "foreshock/number.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "foreshock/parse.hpp"

namespace {

TEST(Number, JsonIsShortestRoundTrip) {
    EXPECT_EQ(foreshock::json_number(50.0), "50.0");
    EXPECT_EQ(foreshock::json_number(-0.0), "-0.0");
    EXPECT_EQ(foreshock::json_number(0.00001), "0.00001");
    EXPECT_EQ(foreshock::json_number(1e15), "1000000000000000.0");
    EXPECT_EQ(foreshock::json_number(1e16), "1e+16");
    EXPECT_EQ(foreshock::json_number(5e-324), "5e-324");
    EXPECT_EQ(foreshock::json_number(1.2345678901234568e17), "1.2345678901234568e+17");
    EXPECT_EQ(foreshock::json_number(std::numeric_limits<double>::infinity()), "null");
    EXPECT_EQ(foreshock::json_number(230.1F), "230.1");
    EXPECT_EQ(foreshock::json_number(1e15F), "1e+15");
}

TEST(Number, DisplayIsShortestRoundTrip) {
    EXPECT_EQ(foreshock::display_number(1.0), "1");
    EXPECT_EQ(foreshock::display_number(50.01), "50.01");
    EXPECT_EQ(foreshock::display_number(1e21), "1000000000000000000000");
    EXPECT_EQ(foreshock::display_number(0.000015), "0.000015");
}

TEST(Parse, WholeFieldNumbers) {
    EXPECT_EQ(foreshock::parse_double("+1.5"), 1.5);
    EXPECT_EQ(foreshock::parse_double("-2"), -2.0);
    EXPECT_FALSE(foreshock::parse_double("1.5x"));
    EXPECT_FALSE(foreshock::parse_double(""));
    EXPECT_FALSE(foreshock::parse_double("--1"));
    EXPECT_EQ(foreshock::parse_int("42"), 42);
    EXPECT_FALSE(foreshock::parse_int("4.2"));
    EXPECT_EQ(foreshock::trim("  a \r"), "a");
}

TEST(Parse, WholeFieldFloats) {
    EXPECT_EQ(foreshock::parse_float("0.1"), 0.1F);
    EXPECT_EQ(foreshock::parse_float("+50"), 50.0F);
    EXPECT_EQ(foreshock::parse_float("1e50"), std::numeric_limits<float>::infinity());
    EXPECT_EQ(foreshock::parse_float("-inf"), -std::numeric_limits<float>::infinity());
    EXPECT_TRUE(std::isnan(foreshock::parse_float("NaN").value_or(0.0F)));
    EXPECT_FALSE(foreshock::parse_float("1,5"));
}

}
