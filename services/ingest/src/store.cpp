#include "store.hpp"

#include <array>
#include <stdexcept>
#include <vector>

#include "foreshock/number.hpp"
#include "foreshock/parse.hpp"

namespace ingest {
namespace {

constexpr const char* TOUCH_SENSOR =
    "INSERT INTO sources (id, kind, rate_hz, last_seen, last_seq) "
    "VALUES ($1, 'sensor', 50, now(), $2::bigint) "
    "ON CONFLICT (id) DO UPDATE SET last_seen = now(), "
    "last_seq = COALESCE(EXCLUDED.last_seq, sources.last_seq)";

constexpr const char* INSERT_CYCLES =
    "INSERT INTO samples (time, source, hz, vrms, quality) "
    "SELECT 'epoch'::timestamptz + u.t * interval '1 microsecond', $1, u.h, u.v, u.q "
    "FROM unnest($2::bigint[], $3::float8[], $4::float4[], $5::int2[]) AS u(t, h, v, q) "
    "ON CONFLICT DO NOTHING";

constexpr const char* LAST_SAMPLE =
    "SELECT (extract(epoch FROM time) * 1000000)::bigint FROM samples "
    "WHERE source = $1 ORDER BY time DESC LIMIT 1";

constexpr const char* LAST_SEQ = "SELECT last_seq FROM sources WHERE id = $1";

constexpr const char* INSERT_POWER =
    "INSERT INTO power_events (source, kind, starts, ends, value, cause) "
    "VALUES ($1, $2, 'epoch'::timestamptz + $3::bigint * interval '1 microsecond', "
    "'epoch'::timestamptz + $4::bigint * interval '1 microsecond', $5::real, $6) ON CONFLICT DO "
    "NOTHING";

constexpr const char* UPSERT_STATUS =
    "INSERT INTO sources (id, kind, rate_hz, lat, lon, firmware, last_seen) "
    "VALUES ($1, 'sensor', 50, $2::float8, $3::float8, $4, now()) "
    "ON CONFLICT (id) DO UPDATE SET "
    "lat = COALESCE(EXCLUDED.lat, sources.lat), "
    "lon = COALESCE(EXCLUDED.lon, sources.lon), "
    "firmware = EXCLUDED.firmware, last_seen = now()";

constexpr std::array<std::pair<const char*, const char*>, 6> STATEMENTS{{
    {"touch_sensor", TOUCH_SENSOR},
    {"insert_cycles", INSERT_CYCLES},
    {"last_sample", LAST_SAMPLE},
    {"last_seq", LAST_SEQ},
    {"insert_power", INSERT_POWER},
    {"upsert_status", UPSERT_STATUS},
}};

std::runtime_error db_error(PGconn* conn) {
    std::string message = PQerrorMessage(conn);
    while (!message.empty() && (message.back() == '\n' || message.back() == ' '))
        message.pop_back();
    return std::runtime_error("db error: " + message);
}

template <typename T, typename Append>
std::string array_literal(const std::vector<T>& values, Append append) {
    std::string out = "{";
    out.reserve(values.size() * 24 + 2);
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i > 0) out.push_back(',');
        append(out, values[i]);
    }
    out.push_back('}');
    return out;
}

std::optional<std::int64_t> single_int(const PgResult& r) {
    if (PQntuples(r.get()) == 0 || PQgetisnull(r.get(), 0, 0)) return std::nullopt;
    return foreshock::parse_int(PQgetvalue(r.get(), 0, 0));
}

}

Store Store::connect(const std::string& url) {
    PgConn conn(PQconnectdb(url.c_str()));
    if (!conn || PQstatus(conn.get()) != CONNECTION_OK) {
        std::string message = conn ? PQerrorMessage(conn.get()) : "out of memory";
        while (!message.empty() && message.back() == '\n') message.pop_back();
        throw std::runtime_error("cannot connect to the database: " + message);
    }
    for (const auto& [name, sql] : STATEMENTS) {
        PgResult r(PQprepare(conn.get(), name, sql, 0, nullptr));
        if (!r || PQresultStatus(r.get()) != PGRES_COMMAND_OK) throw db_error(conn.get());
    }
    return Store(std::move(conn));
}

PgResult Store::exec(const char* statement, std::span<const std::optional<std::string>> params,
                     ExecStatusType expected) {
    std::vector<const char*> values;
    values.reserve(params.size());
    for (const auto& p : params) values.push_back(p ? p->c_str() : nullptr);
    PgResult r(PQexecPrepared(conn_.get(), statement, static_cast<int>(values.size()),
                              values.data(), nullptr, nullptr, 0));
    if (!r || PQresultStatus(r.get()) != expected) throw db_error(conn_.get());
    return r;
}

void Store::command(const char* sql) {
    PgResult r(PQexec(conn_.get(), sql));
    if (!r || PQresultStatus(r.get()) != PGRES_COMMAND_OK) throw db_error(conn_.get());
}

std::optional<std::int64_t> Store::last_sample_us(std::string_view sensor) {
    std::array<std::optional<std::string>, 1> p{std::string(sensor)};
    return single_int(exec("last_sample", p, PGRES_TUPLES_OK));
}

std::optional<std::uint32_t> Store::last_seq(std::string_view sensor) {
    std::array<std::optional<std::string>, 1> p{std::string(sensor)};
    auto v = single_int(exec("last_seq", p, PGRES_TUPLES_OK));
    if (!v || *v < 0 || *v > static_cast<std::int64_t>(UINT32_MAX)) return std::nullopt;
    return static_cast<std::uint32_t>(*v);
}

std::uint64_t Store::write_cycles(std::string_view sensor, const Cycles& c,
                                  std::span<const PowerEvent> events,
                                  std::optional<std::uint32_t> last_seq) {
    std::string id(sensor);
    std::array<std::optional<std::string>, 2> touch{
        id, last_seq ? std::optional(std::to_string(*last_seq)) : std::nullopt};
    std::array<std::optional<std::string>, 5> cycles{
        id,
        array_literal(c.t_us, [](std::string& o, std::int64_t v) { o += std::to_string(v); }),
        array_literal(c.hz, [](std::string& o, double v) { foreshock::append_json(o, v); }),
        array_literal(c.vrms, [](std::string& o, float v) { foreshock::append_json(o, v); }),
        array_literal(c.q, [](std::string& o, std::uint8_t v) { o += std::to_string(v); }),
    };
    command("BEGIN");
    try {
        exec("touch_sensor", touch, PGRES_COMMAND_OK);
        PgResult r = exec("insert_cycles", cycles, PGRES_COMMAND_OK);
        std::uint64_t n =
            static_cast<std::uint64_t>(foreshock::parse_int(PQcmdTuples(r.get())).value_or(0));
        for (const PowerEvent& e : events) {
            std::array<std::optional<std::string>, 6> p{
                id,
                std::string(as_str(e.kind)),
                std::to_string(e.starts_us),
                std::to_string(e.ends_us),
                e.value ? std::optional(foreshock::json_number(*e.value)) : std::nullopt,
                e.cause ? std::optional(std::string(as_str(*e.cause))) : std::nullopt,
            };
            exec("insert_power", p, PGRES_COMMAND_OK);
        }
        command("COMMIT");
        return n;
    } catch (...) {
        PgResult rollback(PQexec(conn_.get(), "ROLLBACK"));
        throw;
    }
}

void Store::write_status(std::string_view sensor, const Status& s) {
    std::array<std::optional<std::string>, 4> p{
        std::string(sensor),
        s.lat ? std::optional(foreshock::json_number(*s.lat)) : std::nullopt,
        s.lon ? std::optional(foreshock::json_number(*s.lon)) : std::nullopt,
        s.fw,
    };
    exec("upsert_status", p, PGRES_COMMAND_OK);
}

bool Store::is_closed() const { return PQstatus(conn_.get()) != CONNECTION_OK; }

}
