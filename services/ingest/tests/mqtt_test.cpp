#include "mqtt.hpp"

#include <gtest/gtest.h>

namespace {

using namespace ingest;

TEST(Mqtt, RemainingLengthRoundTrips) {
    for (std::size_t n : {0UL, 1UL, 127UL, 128UL, 16'383UL, 16'384UL, 2'097'151UL, 268'435'455UL}) {
        std::vector<std::uint8_t> bytes;
        put_remaining_length(bytes, n);
        std::size_t used = 0;
        EXPECT_EQ(read_remaining_length(bytes, used), n);
        EXPECT_EQ(used, bytes.size());
    }
}

TEST(Mqtt, RemainingLengthRejectsFiveBytesAndWaitsForMore) {
    std::size_t used = 0;
    const std::vector<std::uint8_t> too_long{0xFF, 0xFF, 0xFF, 0xFF, 0x01};
    EXPECT_FALSE(read_remaining_length(too_long, used));
    EXPECT_EQ(used, 5U);
    const std::vector<std::uint8_t> partial{0x80};
    EXPECT_FALSE(read_remaining_length(partial, used));
    EXPECT_EQ(used, 0U);
}

}
