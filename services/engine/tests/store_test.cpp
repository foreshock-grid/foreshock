#include "store.hpp"

#include <gtest/gtest.h>
#include <libpq-fe.h>

#include <algorithm>
#include <cstdlib>
#include <stdexcept>
#include <string>

namespace {

using namespace engine;

PgResult query(PGconn* c, const char* sql) {
    PgResult r(PQexec(c, sql));
    EXPECT_TRUE(PQresultStatus(r.get()) == PGRES_TUPLES_OK ||
                PQresultStatus(r.get()) == PGRES_COMMAND_OK)
        << PQerrorMessage(c);
    return r;
}

std::string cell(const PgResult& r, int row, int col) {
    return PQgetisnull(r.get(), row, col) ? "NULL" : PQgetvalue(r.get(), row, col);
}

TEST(Store, ReadsSamplesAndReplacesScores) {
    const char* url = std::getenv("FORESHOCK_TEST_DB");
    if (url == nullptr) {
        GTEST_SKIP() << "needs a database with infra/db/001_schema.sql: set FORESHOCK_TEST_DB";
    }
    PgConn check(PQconnectdb(url));
    ASSERT_EQ(PQstatus(check.get()), CONNECTION_OK);
    query(check.get(),
          "DELETE FROM scores WHERE source = 'test:engine'; "
          "DELETE FROM samples WHERE source = 'test:engine'; "
          "DELETE FROM sources WHERE id = 'test:engine'; "
          "INSERT INTO sources (id, kind, rate_hz) VALUES ('test:engine', 'simulation', 1); "
          "INSERT INTO samples (time, source, hz) SELECT to_timestamp(1000 + s), 'test:engine', "
          "CASE WHEN s = 2 THEN NULL ELSE 50 + s / 1000.0 END FROM generate_series(0, 9) s");

    Store store = Store::connect(url);
    EXPECT_EQ(store.rate_hz("test:engine"), 1.0);
    EXPECT_THROW(store.rate_hz("test:none"), std::runtime_error);
    EXPECT_EQ(store.to_us("1970-01-01T00:16:41Z"), 1'001'000'000);

    auto s = store.samples("test:engine", 1'001'000'000, 1'003'000'000);
    ASSERT_EQ(s.size(), 3U);
    EXPECT_EQ(s[0].t_us, 1'001'000'000);
    EXPECT_EQ(s[0].hz, 50.001);
    EXPECT_EQ(s[1].hz, std::nullopt);
    EXPECT_EQ(s[2].vrms, std::nullopt);
    EXPECT_EQ(store.latest_us("test:engine"), 1'009'000'000);
    EXPECT_EQ(store.latest_us("test:none"), std::nullopt);
    auto after = store.samples_after("test:engine", 1'007'000'000);
    ASSERT_EQ(after.size(), 2U);
    EXPECT_EQ(after[0].t_us, 1'008'000'000);

    Assessment a{12.5F, "first", {Mode{0.2, 0.03, 0.01}}};
    store.write_score("test:engine", "test", 600, 1'009'000'000, a);
    a.score = 80.0F;
    a.reason = "second";
    store.write_score("test:engine", "test", 600, 1'009'000'000, a);

    auto rows =
        query(check.get(),
              "SELECT score, reason, modes->0->>'damping', extract(epoch FROM time)::bigint "
              "FROM scores WHERE source = 'test:engine'");
    ASSERT_EQ(PQntuples(rows.get()), 1);
    EXPECT_EQ(std::stof(cell(rows, 0, 0)), 80.0F);
    EXPECT_EQ(cell(rows, 0, 1), "second");
    EXPECT_EQ(cell(rows, 0, 2), "0.03");
    EXPECT_EQ(cell(rows, 0, 3), "1009");

    query(check.get(),
          "DELETE FROM events WHERE id = 'test:engine'; "
          "INSERT INTO events VALUES ('test:engine', 'normal', to_timestamp(1005), "
          "to_timestamp(1009), 'test', 'test')");
    auto events = store.events();
    auto e = std::find_if(events.begin(), events.end(),
                          [](const Event& x) { return x.id == "test:engine"; });
    ASSERT_NE(e, events.end());
    EXPECT_EQ(e->label, "normal");
    EXPECT_EQ(e->starts_us, 1'005'000'000);
    EXPECT_EQ(e->ends_us, 1'009'000'000);
    auto hits = store.event_scores("test", 600, e->starts_us, e->ends_us);
    ASSERT_EQ(hits.size(), 1U);
    EXPECT_EQ(hits[0].first, "test:engine");
    EXPECT_EQ(hits[0].second.t_us, 1'009'000'000);
    EXPECT_EQ(hits[0].second.score, 80.0F);
    EXPECT_TRUE(store.event_scores("test", 300, e->starts_us, e->ends_us).empty());
    auto sampled = store.sampled_sources(e->starts_us, e->ends_us);
    EXPECT_NE(std::find(sampled.begin(), sampled.end(), "test:engine"), sampled.end());

    query(check.get(),
          "DELETE FROM events WHERE id = 'test:engine'; "
          "DELETE FROM scores WHERE source = 'test:engine'; "
          "DELETE FROM samples WHERE source = 'test:engine'; "
          "DELETE FROM sources WHERE id = 'test:engine'");
}

}
