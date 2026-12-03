#include "store.hpp"

#include <gtest/gtest.h>
#include <libpq-fe.h>

#include <cstdlib>
#include <string>

namespace {

using namespace ingest;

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

TEST(Store, CyclesAndStatusAreStoredOnce) {
    const char* url = std::getenv("FORESHOCK_TEST_DB");
    if (url == nullptr)
        GTEST_SKIP() << "needs a database with infra/db/*.sql: set FORESHOCK_TEST_DB";
    PgConn check(PQconnectdb(url));
    ASSERT_EQ(PQstatus(check.get()), CONNECTION_OK);
    query(check.get(),
          "DELETE FROM power_events WHERE source = 'test-001'; "
          "DELETE FROM samples WHERE source = 'test-001'; "
          "DELETE FROM sources WHERE id = 'test-001'");

    Store store = Store::connect(url);
    auto c = std::get<Cycles>(Cycles::parse(
        R"({"seq":1,"t_us":[1745836380000000,1745836380020001],"hz":[49.98,50.02],"vrms":[231.5,231.0],"q":[0,2]})"));
    const std::vector<PowerEvent> cut{
        {Kind::Interruption, 1745836300000000, 1745836380000000, std::nullopt, Cause::Power}};
    EXPECT_EQ(store.last_sample_us("test-001"), std::nullopt);
    EXPECT_EQ(store.last_seq("test-001"), std::nullopt);
    EXPECT_EQ(store.write_cycles("test-001", c, cut, 1U), 2U);
    EXPECT_EQ(store.write_cycles("test-001", c, cut, std::nullopt), 0U);
    EXPECT_EQ(store.last_seq("test-001"), 1U);
    EXPECT_EQ(store.last_sample_us("test-001"), 1745836380020001);
    auto cuts = query(check.get(),
                      "SELECT count(*) FROM power_events WHERE source = 'test-001' AND kind = "
                      "'interruption' AND cause = 'power'");
    EXPECT_EQ(cell(cuts, 0, 0), "1");
    store.write_status(
        "test-001", std::get<Status>(Status::parse(R"({"fw":"0.1.0","lat":38.75,"lon":-9.15})")));
    store.write_status("test-001", std::get<Status>(Status::parse(R"({"fw":"0.1.1"})")));

    query(check.get(), "SET extra_float_digits = 3");
    auto rows = query(check.get(),
                      "SELECT (extract(epoch FROM time) * 1000000)::bigint, hz, vrms, quality "
                      "FROM samples WHERE source = 'test-001' ORDER BY time");
    ASSERT_EQ(PQntuples(rows.get()), 2);
    EXPECT_EQ(cell(rows, 0, 0), "1745836380000000");
    EXPECT_EQ(std::stod(cell(rows, 0, 1)), 49.98);
    EXPECT_EQ(std::stof(cell(rows, 0, 2)), 231.5F);
    EXPECT_EQ(cell(rows, 0, 3), "0");
    EXPECT_EQ(cell(rows, 1, 0), "1745836380020001");
    EXPECT_EQ(std::stod(cell(rows, 1, 1)), 50.02);
    EXPECT_EQ(std::stof(cell(rows, 1, 2)), 231.0F);
    EXPECT_EQ(cell(rows, 1, 3), "2");

    auto s = query(check.get(),
                   "SELECT kind, rate_hz, lat, lon, firmware FROM sources WHERE id = 'test-001'");
    EXPECT_EQ(cell(s, 0, 0), "sensor");
    EXPECT_EQ(std::stof(cell(s, 0, 1)), 50.0F);
    EXPECT_EQ(std::stod(cell(s, 0, 2)), 38.75);
    EXPECT_EQ(std::stod(cell(s, 0, 3)), -9.15);
    EXPECT_EQ(cell(s, 0, 4), "0.1.1");
}

}
