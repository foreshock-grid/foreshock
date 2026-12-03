#include <gtest/gtest.h>

#include <array>

#include "json.hpp"
#include "text.hpp"

namespace {

using namespace api;

constexpr std::array<Spec, 5> RANGE{{{"source", Field::Text},
                                     {"from", Field::Text},
                                     {"to", Field::Text},
                                     {"points", Field::OptU32},
                                     {"model", Field::OptText}}};

TEST(Query, DecodesLikeAForm) {
    auto pairs = parse_urlencoded("a=1+2&&b=%41%zz&c&=x&d=%ff");
    ASSERT_EQ(pairs.size(), 5U);
    EXPECT_EQ(pairs[0].second, "1 2");
    EXPECT_EQ(pairs[1].second, "A%zz");
    EXPECT_EQ(pairs[2].first, "c");
    EXPECT_EQ(pairs[2].second, "");
    EXPECT_EQ(pairs[3].first, "");
    EXPECT_EQ(pairs[4].second, "\xEF\xBF\xBD");
}

TEST(Query, ReportsTheFirstProblem) {
    EXPECT_EQ(bind_fields(parse_urlencoded(""), RANGE).error, "missing field `source`");
    EXPECT_EQ(bind_fields(parse_urlencoded("source=a&source=b"), RANGE).error,
              "duplicate field `source`");
    EXPECT_EQ(bind_fields(parse_urlencoded("source=a&from=b&to=c&points=x"), RANGE).error,
              "points: invalid digit found in string");
    EXPECT_EQ(bind_fields(parse_urlencoded("points="), RANGE).error,
              "points: cannot parse integer from empty string");
    EXPECT_EQ(bind_fields(parse_urlencoded("points=4294967296"), RANGE).error,
              "points: number too large to fit in target type");
    EXPECT_EQ(bind_fields(parse_urlencoded("points=99999999999x"), RANGE).error,
              "points: number too large to fit in target type");
    EXPECT_EQ(bind_fields(parse_urlencoded("points=-1"), RANGE).error,
              "points: invalid digit found in string");
    Bound ok = bind_fields(parse_urlencoded("source=a&from=b&to=c&points=%2B7&other=1"), RANGE);
    EXPECT_FALSE(ok.error.has_value());
    EXPECT_EQ(ok.number, 7U);
}

TEST(Text, HttpDatesAreRfc7231) {
    EXPECT_EQ(http_date(784111777), "Sun, 06 Nov 1994 08:49:37 GMT");
}

TEST(Text, Utf8IsRepairedAndTrimmed) {
    EXPECT_EQ(from_utf8_lossy("a\xC3"), "a\xEF\xBF\xBD");
    EXPECT_EQ(from_utf8_lossy("\xF0\x9F\x98"), "\xEF\xBF\xBD");
    EXPECT_EQ(from_utf8_lossy("\xE2\x82\xAC"), "\xE2\x82\xAC");
    EXPECT_EQ(from_utf8_lossy("\xED\xA0\x80"), "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD");
    EXPECT_EQ(trim_unicode("\xC2\xA0 x y\xE3\x80\x80"), "x y");
    EXPECT_EQ(count_chars("\xC3\xA9\xE2\x82\xAC"), 2U);
    EXPECT_EQ(fixed(72.5, 0), "72");
    EXPECT_EQ(fixed(73.5, 0), "74");
}

TEST(Json, StringsAndNumbersKeepTheirFormat) {
    std::string out;
    append_string(out, "a\"b\\c\n\x1f\x7f\xC3\xA9");
    EXPECT_EQ(out, "\"a\\\"b\\\\c\\n\\u001f\x7f\xC3\xA9\"");
    out.clear();
    append_value(out,
                 nlohmann::json::parse(R"({"b":1,"a":[1.0,2.5e30,-0.5,true,null,"x"],"c":1e2})"));
    EXPECT_EQ(out, R"({"a":[1.0,2.5e+30,-0.5,true,null,"x"],"b":1,"c":100.0})");
}

std::string reprint(std::string_view text) {
    std::string out;
    append_value(out, parse_jsonb(text));
    return out;
}

TEST(Json, JsonbNumbersReadBackExactly) {
    EXPECT_EQ(reprint("[0.00010993412237017085, 0.12414915619584255, 0.20468111956214458]"),
              "[0.00010993412237017085,0.12414915619584255,0.20468111956214458]");
    EXPECT_EQ(
        reprint(R"({"b": -0, "a": 12345678901234567890123, "c": 1.0, "d": 18446744073709551616})"),
        R"({"a":1.2345678901234568e+22,"b":0,"c":1.0,"d":1.8446744073709552e+19})");
    EXPECT_EQ(reprint(R"(["\u00e9\ud83d\ude00", -9223372036854775808, 9223372036854775807, 1E2])"),
              "[\"\xC3\xA9\xF0\x9F\x98\x80\",-9223372036854775808,9223372036854775807,100.0]");
    EXPECT_THROW(reprint("[1,]"), std::runtime_error);
    EXPECT_THROW(reprint("01"), std::runtime_error);
    EXPECT_THROW(reprint("1e999"), std::runtime_error);
    EXPECT_THROW(reprint("\"\\ud800\""), std::runtime_error);
    EXPECT_NO_THROW(reprint(std::string(127, '[') + std::string(127, ']')));
    EXPECT_THROW(reprint(std::string(128, '[') + std::string(128, ']')), std::runtime_error);
}

}
