#include "status.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

using namespace api;

constexpr std::int64_t NOW = 1'800'000'000'000'000;

Source source(const std::string& id, const std::string& kind,
              std::optional<std::int64_t> last_seen_us) {
    Source s;
    s.id = id;
    s.kind = kind;
    s.rate_hz = 50.0F;
    s.last_seen_us = last_seen_us;
    return s;
}

Latest latest(const std::string& source, const std::string& model, float score) {
    Latest l;
    l.source = source;
    l.score.t_us = NOW - 5'000'000;
    l.score.model = model;
    l.score.window_s = 600;
    l.score.score = score;
    l.score.reason = "raised mostly by mode damping <" + model + ">";
    l.score.modes = nullptr;
    return l;
}

bool has(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

TEST(Status, ConfirmedScoresDecideWhenPresent) {
    std::vector<Latest> l{latest("a", "risk", 85.0F), latest("a", "risk-confirmed", 30.0F),
                          latest("a", "prony", 95.0F), latest("b", "risk", 70.0F)};
    EXPECT_EQ(top(l, "a")->score.model, "risk-confirmed");
    EXPECT_EQ(considered(l, "a").size(), 1U);
    EXPECT_EQ(top(l, "b")->score.score, 70.0F);
    EXPECT_EQ(top(l, "c"), nullptr);
}

TEST(Status, EachSensorGetsAState) {
    std::vector<Source> s{
        source("fs-001", "sensor", NOW - 1'000'000), source("fs-002", "sensor", NOW - 1'000'000),
        source("fs-003", "sensor", NOW - 600'000'000), source("fs-004", "sensor", NOW),
        source("energy-charts:DE-Freiburg", "energy-charts", std::nullopt)};
    std::vector<Latest> l{latest("fs-001", "risk", 20.0F), latest("fs-002", "risk", 75.0F),
                          latest("fs-003", "risk", 90.0F)};
    std::vector<Card> c = cards(s, l, NOW);
    ASSERT_EQ(c.size(), 4U);
    EXPECT_EQ(c[0].state, State::Alert);
    EXPECT_EQ(c[1].state, State::Silent);
    EXPECT_EQ(c[2].state, State::Normal);
    EXPECT_EQ(c[3].state, State::Waiting);
}

TEST(Status, PageShowsTheAlertAndEscapesText) {
    std::vector<Source> s{source("fs-001", "sensor", NOW), source("fs-sim-001", "simulation", {})};
    std::vector<Latest> l{latest("fs-001", "risk", 64.1F), latest("fs-sim-001", "risk", 10.0F)};
    std::string h = render(cards(s, l, NOW), NOW, Lang::En, Profile::Business);
    EXPECT_TRUE(has(h, "Instability detected on 1 of 2 sensor(s)<"));
    EXPECT_TRUE(has(h, ">64<"));
    EXPECT_TRUE(has(h, "dying out too slowly"));
    EXPECT_TRUE(has(h, "mode damping &lt;risk&gt;"));
    EXPECT_FALSE(has(h, "<risk>"));
    EXPECT_TRUE(has(h, "simulation</span>"));
    EXPECT_TRUE(has(h, "updated just now"));
    EXPECT_TRUE(has(h, "No alert in the last 30 days."));
    EXPECT_FALSE(has(h, "<script"));
}

TEST(Status, AlertsComeFirstAndASimulatedAlertSaysSo) {
    std::vector<Source> s{source("fs-001", "sensor", NOW), source("fs-sim-001", "simulation", {})};
    std::vector<Latest> l{latest("fs-001", "risk", 10.0F), latest("fs-sim-001", "risk", 70.0F)};
    std::vector<Card> c = cards(s, l, NOW);
    EXPECT_EQ(c[0].source->id, "fs-sim-001");
    EXPECT_TRUE(
        has(render(c, NOW, Lang::En, Profile::Business), "on 1 of 2 sensor(s) (simulation)"));
}

TEST(Status, ASilentSensorIsNamedUnderANormalBanner) {
    Source shed = source("fs-shed", "sensor", NOW - 600'000'000);
    shed.name = "Arrecadação";
    std::vector<Source> s{source("fs-001", "sensor", NOW), shed};
    std::vector<Latest> l{latest("fs-001", "risk", 10.0F)};
    std::vector<Card> c = cards(s, l, NOW);
    EXPECT_EQ(c[0].source->id, "fs-shed");
    std::string h = render(c, NOW, Lang::Pt, Profile::Business);
    EXPECT_TRUE(
        has(h, "Rede normal<div class=\"notice\">Sem dados de 1 sensor(es): Arrecadação.</div>"));
    std::vector<Card> all_silent = cards(std::span<const Source>(s).subspan(1), {}, NOW);
    EXPECT_FALSE(has(render(all_silent, NOW, Lang::En, Profile::Business), "notice\""));
}

TEST(Status, PortuguesePageWithANameAndTheLastAlert) {
    Source kitchen = source("fs-kitchen", "sensor", NOW);
    kitchen.name = "Cozinha <1>";
    std::vector<Source> s{kitchen};
    std::vector<Latest> l{latest("fs-kitchen", "risk", 20.0F)};
    std::vector<Card> c = cards(s, l, NOW);
    c[0].last_alert = std::make_pair(NOW - 7'200'000'000, 72.4F);
    std::string h = render(c, NOW, Lang::Pt, Profile::Business);
    EXPECT_TRUE(has(h, "lang=\"pt-PT\""));
    EXPECT_TRUE(has(h, "Rede normal"));
    EXPECT_TRUE(has(h, ">Cozinha &lt;1&gt;<"));
    EXPECT_TRUE(has(h, "Sem sinais de instabilidade."));
    EXPECT_TRUE(has(h, "Último alerta há 2 h (pontuação 72)."));
    EXPECT_TRUE(has(h, "atualizado agora mesmo"));
    EXPECT_TRUE(has(h, "Detalhe técnico</summary>fs-kitchen, risk 20.0"));
}

TEST(Status, VoltageAndInterruptionsShowOnASensor) {
    std::vector<Source> s{source("fs-kitchen", "sensor", NOW)};
    std::vector<Latest> l{latest("fs-kitchen", "risk", 20.0F)};
    std::vector<Card> c = cards(s, l, NOW);
    std::string h = render(c, NOW, Lang::Pt, Profile::Business);
    EXPECT_TRUE(has(h, "Sem interrupções nos últimos 30 dias."));
    EXPECT_FALSE(has(h, "Tensão agora"));
    c[0].vrms = 198.4F;
    c[0].power = {Power{"interruption", NOW - 7'200'000'000, NOW - 7'020'000'000, {}, {}},
                  Power{"voltage", NOW - 600'000'000, NOW - 560'000'000, 196.0F, {}}};
    h = render(c, NOW, Lang::Pt, Profile::Business);
    EXPECT_TRUE(has(h, "Tensão agora 198 V, fora dos limites (207–253 V)."));
    EXPECT_TRUE(has(h,
                    "Última interrupção há 2 h, durante 3 min (corte de energia ou da "
                    "ligação)."));
    EXPECT_TRUE(has(h, "Última tensão fora dos limites há 10 min (196 V, durante 40 s)."));
    h = render(c, NOW, Lang::En, Profile::Business);
    EXPECT_TRUE(has(h, "Last interruption 2 h ago, for 3 min (power or connection cut)."));
    c[0].power[0].cause = "power";
    h = render(c, NOW, Lang::Pt, Profile::Home);
    EXPECT_TRUE(has(h, "Último corte de energia há 2 h, durante 3 min (o sensor reiniciou)."));
    c[0].power[0].cause = "connection";
    h = render(c, NOW, Lang::En, Profile::Home);
    EXPECT_TRUE(has(h,
                    "Last data gap 2 h ago, for 3 min (the sensor stayed on; the connection "
                    "was lost)."));
}

TEST(Status, TheHomeProfileHidesScoresAndTechnicalDetail) {
    std::vector<Source> s{source("fs-kitchen", "sensor", NOW)};
    std::vector<Latest> l{latest("fs-kitchen", "risk", 20.0F)};
    std::vector<Card> c = cards(s, l, NOW);
    c[0].last_alert = std::make_pair(NOW - 10'800'000'000, 72.0F);
    std::string h = render(c, NOW, Lang::Pt, Profile::Home);
    EXPECT_TRUE(has(h, "Último alerta há 3 h."));
    EXPECT_FALSE(has(h, "pontuação"));
    EXPECT_FALSE(has(h, "Pontuação"));
    EXPECT_FALSE(has(h, "Detalhe técnico"));
    EXPECT_FALSE(has(h, "<a href=\"/\">"));
    EXPECT_TRUE(has(render(c, NOW, Lang::Pt, Profile::Business), "(pontuação 72)."));
}

TEST(Status, AnAlertCanBeAcknowledgedInTheBusinessProfile) {
    std::vector<Source> s{source("fs-kitchen", "sensor", NOW)};
    std::vector<Latest> l{latest("fs-kitchen", "risk", 80.0F)};
    std::vector<Card> c = cards(s, l, NOW);
    std::string h = render(c, NOW, Lang::Pt, Profile::Business);
    EXPECT_TRUE(
        has(h, "<a href=\"/status/ack?source=fs-kitchen&amp;lang=pt\">Confirmar que já vi</a>"));
    EXPECT_FALSE(has(render(c, NOW, Lang::Pt, Profile::Home), "/status/ack"));
    c[0].ack = std::make_pair(std::string("Ana <b>"), NOW - 300'000'000);
    h = render(c, NOW, Lang::Pt, Profile::Business);
    EXPECT_TRUE(has(h, "Confirmado por Ana &lt;b&gt; há 5 min."));
    EXPECT_FALSE(has(h, "/status/ack"));
    c[0].ack = std::make_pair(std::string("Ana"), NOW - 2'000'000);
    h = render(c, NOW, Lang::Pt, Profile::Business);
    EXPECT_TRUE(has(h, "Confirmado por Ana agora mesmo."));
    std::string page = ack_page(s[0], Lang::En);
    EXPECT_TRUE(has(page, "name=\"source\" value=\"fs-kitchen\""));
    EXPECT_FALSE(has(page, "http-equiv"));
}

TEST(Status, LanguageFollowsTheQueryThenThePhone) {
    EXPECT_EQ(pick_lang({}, "pt-PT,pt;q=0.9,en;q=0.8"), Lang::Pt);
    EXPECT_EQ(pick_lang({}, "en-GB,pt;q=0.5"), Lang::En);
    EXPECT_EQ(pick_lang("en", "pt-BR"), Lang::En);
    EXPECT_EQ(pick_lang("pt", {}), Lang::Pt);
    EXPECT_EQ(pick_lang({}, {}), Lang::En);
}

TEST(Status, EmptySiteSaysSo) {
    EXPECT_TRUE(has(render({}, NOW, Lang::En, Profile::Business), "No sensors yet"));
    EXPECT_TRUE(has(render({}, NOW, Lang::Pt, Profile::Business), "Ainda sem sensores"));
}

TEST(Status, AgesReadNaturally) {
    EXPECT_EQ(ago(Lang::En, NOW, NOW - 42'000'000), "42 s ago");
    EXPECT_EQ(ago(Lang::En, NOW, NOW - 180'000'000), "3 min ago");
    EXPECT_EQ(ago(Lang::Pt, NOW, NOW - 7'200'000'000), "há 2 h");
    EXPECT_EQ(ago(Lang::Pt, NOW, NOW - 345'600'000'000), "há 4 dias");
    EXPECT_EQ(ago(Lang::En, NOW, NOW + 5'000'000), "just now");
    EXPECT_EQ(ago(Lang::Pt, NOW, NOW - 9'000'000), "agora mesmo");
}

}
