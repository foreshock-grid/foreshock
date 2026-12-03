#include "store.hpp"

#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "foreshock/number.hpp"
#include "foreshock/parse.hpp"

namespace engine {
namespace {

constexpr const char* TO_US =
    "SELECT (extract(epoch FROM $1::text::timestamptz) * 1000000)::bigint";

constexpr const char* RATE_HZ = "SELECT rate_hz FROM sources WHERE id = $1";

constexpr const char* SAMPLES =
    "SELECT (extract(epoch FROM time) * 1000000)::bigint, hz, vrms "
    "FROM samples "
    "WHERE source = $1 "
    "AND time >= 'epoch'::timestamptz + $2 * interval '1 microsecond' "
    "AND time <= 'epoch'::timestamptz + $3 * interval '1 microsecond' "
    "ORDER BY time";

constexpr const char* SAMPLES_AFTER =
    "SELECT (extract(epoch FROM time) * 1000000)::bigint, hz, vrms "
    "FROM samples "
    "WHERE source = $1 "
    "AND time > 'epoch'::timestamptz + $2 * interval '1 microsecond' "
    "ORDER BY time";

constexpr const char* LATEST =
    "SELECT (extract(epoch FROM max(time)) * 1000000)::bigint FROM samples WHERE source = $1";

constexpr const char* LIVE_SENSORS =
    "SELECT id, rate_hz FROM sources "
    "WHERE kind = 'sensor' AND rate_hz IS NOT NULL "
    "AND last_seen > now() - interval '2 minutes' "
    "ORDER BY id";

constexpr const char* UPSERT_SCORE =
    "INSERT INTO scores (time, source, model, window_s, score, reason, modes) "
    "VALUES ('epoch'::timestamptz + $1 * interval '1 microsecond', $2, $3, $4, $5, $6, $7) "
    "ON CONFLICT (source, model, window_s, time) DO UPDATE SET "
    "score = EXCLUDED.score, reason = EXCLUDED.reason, modes = EXCLUDED.modes";

constexpr const char* EVENTS =
    "SELECT id, label, (extract(epoch FROM starts) * 1000000)::bigint, "
    "(extract(epoch FROM ends) * 1000000)::bigint FROM events ORDER BY starts, id";

constexpr const char* EVENT_SCORES =
    "SELECT source, (extract(epoch FROM time) * 1000000)::bigint, score "
    "FROM scores "
    "WHERE model = $1 AND window_s = $2 "
    "AND time >= 'epoch'::timestamptz + $3 * interval '1 microsecond' "
    "AND time <= 'epoch'::timestamptz + $4 * interval '1 microsecond' "
    "ORDER BY source, time";

constexpr const char* SAMPLED =
    "SELECT DISTINCT source FROM samples "
    "WHERE time >= 'epoch'::timestamptz + $1 * interval '1 microsecond' "
    "AND time <= 'epoch'::timestamptz + $2 * interval '1 microsecond' "
    "ORDER BY source";

constexpr std::array<std::pair<const char*, const char*>, 10> STATEMENTS{{
    {"to_us", TO_US},
    {"rate_hz", RATE_HZ},
    {"samples", SAMPLES},
    {"samples_after", SAMPLES_AFTER},
    {"latest", LATEST},
    {"live_sensors", LIVE_SENSORS},
    {"upsert_score", UPSERT_SCORE},
    {"events", EVENTS},
    {"event_scores", EVENT_SCORES},
    {"sampled", SAMPLED},
}};

template <typename T>
std::string pg_real(T x) {
    if (std::isnan(x)) return "NaN";
    if (std::isinf(x)) return x < 0 ? "-Infinity" : "Infinity";
    return foreshock::json_number(x);
}

std::string pg_us(std::int64_t us) { return pg_real(static_cast<double>(us)); }

std::string trimmed(const char* message) {
    std::string s = message;
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
    return s;
}

class DbError : public std::runtime_error {
  public:
    explicit DbError(const std::string& cause)
        : std::runtime_error("db error\n\nCaused by:\n    " + cause), cause_(cause) {}
    const std::string& cause() const { return cause_; }

  private:
    std::string cause_;
};

std::string db_cause(PGconn* conn, const PGresult* r) {
    const char* severity = r ? PQresultErrorField(r, PG_DIAG_SEVERITY) : nullptr;
    const char* primary = r ? PQresultErrorField(r, PG_DIAG_MESSAGE_PRIMARY) : nullptr;
    if (severity == nullptr || primary == nullptr) return trimmed(PQerrorMessage(conn));
    std::string out = std::string(severity) + ": " + primary;
    if (const char* detail = PQresultErrorField(r, PG_DIAG_MESSAGE_DETAIL)) {
        out += "\nDETAIL: " + std::string(detail);
    }
    if (const char* hint = PQresultErrorField(r, PG_DIAG_MESSAGE_HINT)) {
        out += "\nHINT: " + std::string(hint);
    }
    return out;
}

const char* cell(const PgResult& r, int row, int col) { return PQgetvalue(r.get(), row, col); }

bool null(const PgResult& r, int row, int col) { return PQgetisnull(r.get(), row, col) != 0; }

std::int64_t int_cell(const PgResult& r, int row, int col) {
    auto v = foreshock::parse_int(cell(r, row, col));
    if (!v) throw std::runtime_error("db error: not an integer: " + std::string(cell(r, row, col)));
    return *v;
}

double double_cell(const PgResult& r, int row, int col) {
    auto v = foreshock::parse_double(cell(r, row, col));
    if (!v) throw std::runtime_error("db error: not a number: " + std::string(cell(r, row, col)));
    return *v;
}

float float_cell(const PgResult& r, int row, int col) {
    auto v = foreshock::parse_float(cell(r, row, col));
    if (!v) throw std::runtime_error("db error: not a number: " + std::string(cell(r, row, col)));
    return *v;
}

std::string int4(std::uint32_t v) {
    if (v > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
        throw std::runtime_error("out of range integral type conversion attempted");
    }
    return std::to_string(v);
}

std::vector<Sample> sample_rows(const PgResult& r) {
    int n = PQntuples(r.get());
    std::vector<Sample> out;
    out.reserve(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        Sample s{int_cell(r, i, 0), std::nullopt, std::nullopt};
        if (!null(r, i, 1)) s.hz = double_cell(r, i, 1);
        if (!null(r, i, 2)) s.vrms = float_cell(r, i, 2);
        out.push_back(s);
    }
    return out;
}

std::string modes_json(const std::vector<Mode>& modes) {
    std::string out = "[";
    for (std::size_t i = 0; i < modes.size(); ++i) {
        if (i > 0) out.push_back(',');
        out += "{\"hz\":";
        foreshock::append_json(out, modes[i].hz);
        out += ",\"damping\":";
        foreshock::append_json(out, modes[i].damping);
        out += ",\"amplitude\":";
        foreshock::append_json(out, modes[i].amplitude);
        out.push_back('}');
    }
    out.push_back(']');
    return out;
}

}

Store Store::connect(const std::string& url) {
    PgConn conn(PQconnectdb(url.c_str()));
    if (!conn || PQstatus(conn.get()) != CONNECTION_OK) {
        std::string message = conn ? trimmed(PQerrorMessage(conn.get())) : "out of memory";
        throw std::runtime_error("cannot connect to the database: " + message);
    }
    for (const auto& [name, sql] : STATEMENTS) {
        PgResult r(PQprepare(conn.get(), name, sql, 0, nullptr));
        if (!r || PQresultStatus(r.get()) != PGRES_COMMAND_OK) {
            throw DbError(db_cause(conn.get(), r.get()));
        }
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
    if (!r || PQresultStatus(r.get()) != expected) {
        throw DbError(db_cause(conn_.get(), r.get()));
    }
    return r;
}

std::int64_t Store::to_us(std::string_view time) {
    std::array<std::optional<std::string>, 1> p{std::string(time)};
    PgResult r;
    try {
        r = exec("to_us", p, PGRES_TUPLES_OK);
    } catch (const DbError& e) {
        throw std::runtime_error("not a time: " + std::string(time) +
                                 "\n\nCaused by:\n    0: db error\n    1: " + e.cause());
    }
    return int_cell(r, 0, 0);
}

double Store::rate_hz(std::string_view source) {
    std::array<std::optional<std::string>, 1> p{std::string(source)};
    PgResult r = exec("rate_hz", p, PGRES_TUPLES_OK);
    if (PQntuples(r.get()) == 0) throw std::runtime_error("unknown source " + std::string(source));
    if (null(r, 0, 0)) {
        throw std::runtime_error("source " + std::string(source) + " has no rate_hz");
    }
    return static_cast<double>(float_cell(r, 0, 0));
}

std::vector<Sample> Store::samples(std::string_view source, std::int64_t from_us,
                                   std::int64_t to_us) {
    std::array<std::optional<std::string>, 3> p{std::string(source), pg_us(from_us), pg_us(to_us)};
    return sample_rows(exec("samples", p, PGRES_TUPLES_OK));
}

std::vector<Sample> Store::samples_after(std::string_view source, std::int64_t after_us) {
    std::array<std::optional<std::string>, 2> p{std::string(source), pg_us(after_us)};
    return sample_rows(exec("samples_after", p, PGRES_TUPLES_OK));
}

std::optional<std::int64_t> Store::latest_us(std::string_view source) {
    std::array<std::optional<std::string>, 1> p{std::string(source)};
    PgResult r = exec("latest", p, PGRES_TUPLES_OK);
    if (PQntuples(r.get()) != 1)
        throw std::runtime_error("query returned an unexpected number of rows");
    if (null(r, 0, 0)) return std::nullopt;
    return int_cell(r, 0, 0);
}

std::vector<std::pair<std::string, double>> Store::live_sensors() {
    PgResult r = exec("live_sensors", {}, PGRES_TUPLES_OK);
    int n = PQntuples(r.get());
    std::vector<std::pair<std::string, double>> out;
    out.reserve(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        out.emplace_back(cell(r, i, 0), static_cast<double>(float_cell(r, i, 1)));
    }
    return out;
}

std::vector<Event> Store::events() {
    PgResult r = exec("events", {}, PGRES_TUPLES_OK);
    int n = PQntuples(r.get());
    std::vector<Event> out;
    out.reserve(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        out.push_back(Event{cell(r, i, 0), cell(r, i, 1), int_cell(r, i, 2), int_cell(r, i, 3)});
    }
    return out;
}

std::vector<std::string> Store::sampled_sources(std::int64_t from_us, std::int64_t to_us) {
    std::array<std::optional<std::string>, 2> p{pg_us(from_us), pg_us(to_us)};
    PgResult r = exec("sampled", p, PGRES_TUPLES_OK);
    int n = PQntuples(r.get());
    std::vector<std::string> out;
    out.reserve(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) out.emplace_back(cell(r, i, 0));
    return out;
}

std::vector<std::pair<std::string, Point>> Store::event_scores(std::string_view model,
                                                               std::uint32_t window_s,
                                                               std::int64_t from_us,
                                                               std::int64_t to_us) {
    std::array<std::optional<std::string>, 4> p{std::string(model), int4(window_s), pg_us(from_us),
                                                pg_us(to_us)};
    PgResult r = exec("event_scores", p, PGRES_TUPLES_OK);
    int n = PQntuples(r.get());
    std::vector<std::pair<std::string, Point>> out;
    out.reserve(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        out.emplace_back(cell(r, i, 0), Point{int_cell(r, i, 1), float_cell(r, i, 2)});
    }
    return out;
}

void Store::write_score(std::string_view source, std::string_view model, std::uint32_t window_s,
                        std::int64_t end_us, const Assessment& a) {
    std::string modes = modes_json(a.modes);
    std::array<std::optional<std::string>, 7> p{
        pg_us(end_us), std::string(source), std::string(model), int4(window_s), pg_real(a.score),
        a.reason,      std::move(modes)};
    exec("upsert_score", p, PGRES_COMMAND_OK);
}

}
