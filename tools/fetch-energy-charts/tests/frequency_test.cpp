#include "frequency.hpp"

#include <gtest/gtest.h>

namespace {

using namespace fetch;

TEST(Frequency, CsvKeepsGapsAsEmptyValues) {
    auto f = parse_frequency(R"({"unix_seconds":[1.0,2.0],"data":[50.01,null]})");
    if (!f.has_value()) {
        FAIL();
    }
    EXPECT_EQ(to_csv(f.value()), "unix_seconds,hz\n1,50.01\n2,\n");
    EXPECT_EQ(step_text(f.value()), "Some(1.0)");
}

TEST(Frequency, NumbersUseShortestRoundTrip) {
    Frequency f;
    f.unix_seconds = {1745834400.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0};
    f.hz = {50.01, 49.999, 0.1, -0.0015, 1e21, 0.30000000000000004, std::nullopt};
    EXPECT_EQ(to_csv(f),
              "unix_seconds,hz\n1745834400,50.01\n1,49.999\n2,0.1\n3,-0.0015\n"
              "4,1000000000000000000000\n5,0.30000000000000004\n6,\n");
}

TEST(Frequency, RejectsMalformedInput) {
    for (const char* bad : {"", "[]", R"({"unix_seconds":"x"})", R"({"data":["50"]})", "{"}) {
        EXPECT_FALSE(parse_frequency(bad).has_value()) << bad;
    }
    auto empty = parse_frequency("{}");
    if (!empty.has_value()) {
        FAIL();
    }
    EXPECT_EQ(step_text(empty.value()), "None");
}

}
