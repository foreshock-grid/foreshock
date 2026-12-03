#include "notify.hpp"

#include <gtest/gtest.h>

#include <set>
#include <string>
#include <vector>

namespace {

using namespace api;

constexpr std::int64_t NOW = 1'764'331'200'000'000;

Source source(const std::string& id, std::optional<std::string> name,
              std::optional<std::int64_t> seen) {
    Source s;
    s.id = id;
    s.name = std::move(name);
    s.kind = "sensor";
    s.rate_hz = 50.0F;
    s.last_seen_us = seen;
    return s;
}

Latest latest(const std::string& id, float score) {
    Latest l;
    l.source = id;
    l.score.t_us = NOW;
    l.score.model = "risk";
    l.score.window_s = 600;
    l.score.score = score;
    l.score.reason = "raised mostly by band power";
    l.score.modes = nlohmann::json::array();
    return l;
}

Power cut(std::int64_t starts_us, std::optional<std::string> cause) {
    return Power{"interruption", starts_us, starts_us + 180'000'000, {}, std::move(cause)};
}

TEST(Notify, TheFirstRoundOnlyRecordsWhatIsThere) {
    std::vector<Source> s{source("fs-kitchen", "Kitchen", NOW)};
    std::vector<Latest> l{latest("fs-kitchen", 80.0F)};
    std::vector<Card> c = cards(s, l, NOW);
    c[0].power = {cut(NOW - 600'000'000, "power")};
    Watcher w;
    std::set<Topic> all = defaults(Profile::Business);
    EXPECT_TRUE(w.step(c, Lang::En, all).empty());
    EXPECT_TRUE(w.step(c, Lang::En, all).empty());
}

TEST(Notify, AnAlertNotifiesOnceWhenItStarts) {
    std::vector<Source> s{source("fs-kitchen", "Kitchen", NOW)};
    std::vector<Latest> calm{latest("fs-kitchen", 20.0F)};
    std::vector<Latest> high{latest("fs-kitchen", 72.0F)};
    Watcher w;
    std::set<Topic> all = defaults(Profile::Business);
    EXPECT_TRUE(w.step(cards(s, calm, NOW), Lang::En, all).empty());
    std::vector<Notice> n = w.step(cards(s, high, NOW), Lang::En, all);
    ASSERT_EQ(n.size(), 1U);
    EXPECT_EQ(n[0].title, "Instability at Kitchen");
    EXPECT_EQ(n[0].message, "Slow grid oscillation stronger than usual. Risk 72 (60).");
    EXPECT_TRUE(w.step(cards(s, high, NOW), Lang::En, all).empty());
}

TEST(Notify, AHomeHearsAboutPowerButNotInstability) {
    std::vector<Source> s{source("fs-kitchen", "Cozinha", NOW)};
    std::vector<Latest> calm{latest("fs-kitchen", 20.0F)};
    std::vector<Latest> high{latest("fs-kitchen", 72.0F)};
    Watcher w;
    std::set<Topic> home = defaults(Profile::Home);
    EXPECT_TRUE(w.step(cards(s, calm, NOW), Lang::Pt, home).empty());
    std::vector<Card> c = cards(s, high, NOW);
    c[0].power = {cut(NOW - 600'000'000, "power")};
    std::vector<Notice> n = w.step(c, Lang::Pt, home);
    std::vector<Notice> expected{
        Notice{Topic::Power, "Corte de energia em Cozinha", "Durante 3 min; a energia voltou.", 4}};
    EXPECT_EQ(n, expected);
    c[0].power = {cut(NOW - 300'000'000, "connection")};
    EXPECT_TRUE(w.step(c, Lang::Pt, home).empty());
}

TEST(Notify, ASensorGoingSilentNotifiesABusiness) {
    Watcher w;
    std::set<Topic> all = defaults(Profile::Business);
    std::vector<Source> live{source("fs-garage", std::nullopt, NOW)};
    std::vector<Latest> l{latest("fs-garage", 10.0F)};
    EXPECT_TRUE(w.step(cards(live, l, NOW), Lang::En, all).empty());
    std::vector<Source> gone{source("fs-garage", std::nullopt, NOW - 200'000'000)};
    std::vector<Notice> n = w.step(cards(gone, l, NOW), Lang::En, all);
    ASSERT_FALSE(n.empty());
    EXPECT_EQ(n[0].title, "No data from fs-garage");
    EXPECT_TRUE(w.step(cards(gone, l, NOW), Lang::En, all).empty());
}

TEST(Notify, TopicsParseFromAList) {
    EXPECT_EQ(parse_topics("power, voltage"), (std::set<Topic>{Topic::Power, Topic::Voltage}));
    EXPECT_TRUE(parse_topics("").empty());
    EXPECT_THROW(parse_topics("rain"), std::runtime_error);
    EXPECT_NO_THROW(Ntfy::create("https://ntfy.sh/foreshock-test", std::nullopt));
    EXPECT_THROW(Ntfy::create("https://ntfy.sh/", std::nullopt), std::runtime_error);
}

TEST(Notify, TheRequestBodyUsesSortedKeysAndEscapes) {
    Ntfy n = Ntfy::create("https://ntfy.sh/t", std::nullopt);
    Notice notice{Topic::Power, "a\"b", "line\n\x01", 4};
    EXPECT_EQ(n.body(notice),
              "{\"message\":\"line\\n\\u0001\",\"priority\":4,\"tags\":[\"zap\"],"
              "\"title\":\"a\\\"b\",\"topic\":\"t\"}");
}

}
