#include "voltage.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <optional>
#include <vector>

namespace {

using namespace engine;

Window window(std::optional<std::vector<double>> vrms) {
    return Window{"x", 0, 600, 1.0, std::vector<double>(600, 50.0), std::move(vrms)};
}

TEST(Voltage, NominalVoltageScoresZero) {
    Assessment a = Voltage{}.assess(window(std::vector<double>(600, 230.0)));
    EXPECT_EQ(a.score, 0.0F) << a.reason;
}

TEST(Voltage, LastMinuteOvervoltageRaisesTheScore) {
    std::vector<double> v(600, 230.0);
    for (std::size_t i = 540; i < v.size(); ++i) v[i] = 241.5;
    Assessment a = Voltage{}.assess(window(v));
    EXPECT_LT(std::fabs(a.score - 50.0F), 0.01F) << a.score;
    EXPECT_NE(a.reason.find("241.5 V (+5.0 %"), std::string::npos) << a.reason;
}

TEST(Voltage, UndervoltageCountsAndScoreIsCapped) {
    Assessment a = Voltage{}.assess(window(std::vector<double>(600, 180.0)));
    EXPECT_EQ(a.score, 100.0F);
    EXPECT_NE(a.reason.find("-21.7 %"), std::string::npos) << a.reason;
}

TEST(Voltage, MissingVoltageScoresZero) {
    Assessment a = Voltage{}.assess(window(std::nullopt));
    EXPECT_EQ(a.score, 0.0F);
    EXPECT_EQ(a.reason, "no voltage in this window");
}

}
