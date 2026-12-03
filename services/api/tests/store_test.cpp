#include <gtest/gtest.h>
#include <libpq-fe.h>

#include <cmath>
#include <cstdlib>
#include <string>

#include "db.hpp"

namespace {

using namespace api;

void run(PGconn* c, const std::string& sql) {
    PgResult r(PQexec(c, sql.c_str()));
    ASSERT_TRUE(PQresultStatus(r.get()) == PGRES_TUPLES_OK ||
                PQresultStatus(r.get()) == PGRES_COMMAND_OK)
        << PQerrorMessage(c);
}

TEST(Store, ReadsBucketsScoresAndSources) {
    const char* url = std::getenv("FORESHOCK_TEST_DB");
    if (url == nullptr) {
        GTEST_SKIP() << "needs a database with infra/db/001_schema.sql: set FORESHOCK_TEST_DB";
    }
    PgConn setup(PQconnectdb(url));
    ASSERT_EQ(PQstatus(setup.get()), CONNECTION_OK);
    run(setup.get(),
        "DELETE FROM scores WHERE source = 'test:api'; "
        "DELETE FROM samples WHERE source = 'test:api'; "
        "DELETE FROM sources WHERE id = 'test:api'; "
        "INSERT INTO sources (id, kind, rate_hz, licence) VALUES ('test:api', 'simulation', 1, "
        "'none'); "
        "INSERT INTO samples (time, source, hz) SELECT to_timestamp(1000 + s), 'test:api', "
        "CASE WHEN s IN (2, 3) THEN NULL ELSE 50 + s / 100.0 END FROM generate_series(0, 9) s; "
        "DELETE FROM samples WHERE source = 'test:api' AND time = to_timestamp(1006) OR source = "
        "'test:api' AND time = to_timestamp(1007); "
        "INSERT INTO scores (time, source, model, window_s, score, reason, modes) "
        "VALUES (to_timestamp(1005), 'test:api', 'm', 600, 42, 'r', '[]'), "
        "(to_timestamp(1005), 'test:api', 'n', 600, 7, 's', '[]'), "
        "(to_timestamp(1003), 'test:api', 'm', 600, 99, 'old', '[]'), "
        "(to_timestamp(1005 - 86401), 'test:api', 'stale', 600, 1, 'stale', '[]')");

    Db db(url);
    EXPECT_EQ(db.rate_hz("test:api"), 1.0);
    EXPECT_EQ(db.rate_hz("test:none"), std::nullopt);
    EXPECT_EQ(db.to_us("1970-01-01T00:16:41Z"), 1'001'000'000);
    EXPECT_EQ(db.to_us("not a time"), std::nullopt);
    std::vector<Source> s = db.sources();
    const Source* me = nullptr;
    for (const Source& x : s) {
        if (x.id == "test:api") me = &x;
    }
    ASSERT_NE(me, nullptr);
    EXPECT_EQ(me->licence, "none");

    std::int64_t from = 1'000'000'000;
    std::int64_t to = 1'009'000'000;
    std::int64_t b = bucket_us(from, to, 1.0, 5);
    EXPECT_EQ(b, 2'000'000);
    Series series = db.samples("test:api", from, to, b);
    EXPECT_EQ(series.t_us, (std::vector<std::int64_t>{1'000'000'000, 1'002'000'000, 1'004'000'000,
                                                      1'008'000'000}));
    ASSERT_EQ(series.hz.size(), 4U);
    EXPECT_NEAR(series.hz.at(0).value_or(0.0), 50.005, 1e-9);
    EXPECT_EQ(series.hz[1], std::nullopt);
    EXPECT_EQ(series.vrms, (std::vector<std::optional<double>>(4, std::nullopt)));

    EXPECT_EQ(db.scores("test:api", from, to, std::nullopt).size(), 3U);
    std::vector<Score> m = db.scores("test:api", from, to, "m");
    ASSERT_EQ(m.size(), 2U);
    EXPECT_EQ(m[1].t_us, 1'005'000'000);
    EXPECT_EQ(m[1].score, 42.0F);

    std::vector<Latest> latest = db.latest();
    std::vector<const Latest*> mine;
    for (const Latest& l : latest) {
        if (l.source == "test:api") mine.push_back(&l);
    }
    ASSERT_EQ(mine.size(), 2U);
    EXPECT_EQ(mine[0]->score.model, "m");
    EXPECT_EQ(mine[0]->score.score, 42.0F);

    run(setup.get(),
        "DELETE FROM scores WHERE source = 'test:api'; "
        "DELETE FROM samples WHERE source = 'test:api'; "
        "DELETE FROM sources WHERE id = 'test:api'");
}

TEST(Store, AnAcknowledgementCountsOnlyForTheCurrentAlert) {
    const char* url = std::getenv("FORESHOCK_TEST_DB");
    if (url == nullptr) {
        GTEST_SKIP() << "needs a database with infra/db/*.sql: set FORESHOCK_TEST_DB";
    }
    PgConn setup(PQconnectdb(url));
    ASSERT_EQ(PQstatus(setup.get()), CONNECTION_OK);
    std::string clean =
        "DELETE FROM acks WHERE source = 'test:ack'; "
        "DELETE FROM scores WHERE source = 'test:ack'; "
        "DELETE FROM sources WHERE id = 'test:ack'";
    run(setup.get(),
        clean +
            "; INSERT INTO sources (id, kind, rate_hz) VALUES ('test:ack', 'simulation', 50); "
            "INSERT INTO scores (time, source, model, window_s, score, reason) VALUES "
            "(now() - interval '3 min', 'test:ack', 'm', 600, 70, 'a'), "
            "(now() - interval '2 min', 'test:ack', 'm', 600, 30, 'b'), "
            "(now() - interval '1 min', 'test:ack', 'm', 600, 80, 'c'); "
            "INSERT INTO acks (source, time, name) VALUES ('test:ack', now() - interval '150 s', "
            "'Old')");

    Db db(url);
    std::vector<std::string> models{"m"};
    EXPECT_EQ(db.last_ack("test:ack", models), std::nullopt);
    EXPECT_TRUE(db.add_ack("test:ack", "Ana"));
    EXPECT_FALSE(db.add_ack("test:none", "Ana"));
    auto ack = db.last_ack("test:ack", models);
    ASSERT_TRUE(ack.has_value());
    EXPECT_EQ(ack.value_or(std::pair<std::string, std::int64_t>{}).first, "Ana");

    run(setup.get(), clean);
}

}
