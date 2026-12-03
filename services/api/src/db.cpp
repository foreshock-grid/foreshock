#include "db.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "foreshock/number.hpp"
#include "foreshock/parse.hpp"
#include "json.hpp"

namespace api {
namespace {

constexpr const char* TO_US =
    "SELECT (extract(epoch FROM $1::text::timestamptz) * 1000000)::bigint";

constexpr const char* SOURCES =
    "SELECT id, kind, region, lat, lon, rate_hz, licence, "
    "(extract(epoch FROM last_seen) * 1000000)::bigint, name FROM sources ORDER BY id";

constexpr const char* RATE_HZ = "SELECT rate_hz FROM sources WHERE id = $1";

constexpr const char* LAST_ALERT =
    "SELECT (extract(epoch FROM time) * 1000000)::bigint, score FROM scores "
    "WHERE source = $1 AND model = ANY($2) AND score >= 60 AND time > now() - interval '30 days' "
    "ORDER BY time DESC LIMIT 1";

constexpr const char* LAST_ACK =
    "SELECT name, (extract(epoch FROM time) * 1000000)::bigint FROM acks "
    "WHERE source = $1 AND time > COALESCE((SELECT max(time) FROM scores "
    "WHERE source = $1 AND model = ANY($2) AND score < 60 AND time > now() - interval '30 days'), "
    "'-infinity') "
    "ORDER BY time DESC LIMIT 1";

constexpr const char* ADD_ACK =
    "INSERT INTO acks (source, name) SELECT id, $2 FROM sources WHERE id = $1";

constexpr const char* LAST_POWER =
    "SELECT DISTINCT ON (kind) kind, "
    "(extract(epoch FROM starts) * 1000000)::bigint, (extract(epoch FROM ends) * 1000000)::bigint, "
    "value, cause "
    "FROM power_events WHERE source = $1 AND ends > now() - interval '30 days' "
    "ORDER BY kind, starts DESC";

constexpr const char* LAST_VRMS =
    "SELECT vrms FROM samples "
    "WHERE source = $1 AND time > now() - interval '2 minutes' AND vrms IS NOT NULL "
    "ORDER BY time DESC LIMIT 1";

constexpr const char* SAMPLES =
    "SELECT (floor((extract(epoch FROM time) * 1000000)::float8 / $4) * $4)::bigint AS b, "
    "avg(hz), avg(vrms)::float8 "
    "FROM samples "
    "WHERE source = $1 "
    "AND time >= 'epoch'::timestamptz + $2 * interval '1 microsecond' "
    "AND time <= 'epoch'::timestamptz + $3 * interval '1 microsecond' "
    "GROUP BY b ORDER BY b";

constexpr const char* SAMPLES_1S =
    "SELECT (floor((extract(epoch FROM time) * 1000000)::float8 / $4) * $4)::bigint AS b, "
    "sum(hz * n_hz) / nullif(sum(n_hz), 0), sum(vrms * n_vrms) / nullif(sum(n_vrms), 0) "
    "FROM samples_1s "
    "WHERE source = $1 "
    "AND time >= 'epoch'::timestamptz + $2 * interval '1 microsecond' "
    "AND time <= 'epoch'::timestamptz + $3 * interval '1 microsecond' "
    "GROUP BY b ORDER BY b";

constexpr const char* HAS_1S = "SELECT to_regclass('samples_1s') IS NOT NULL";

constexpr const char* SCORES =
    "SELECT (extract(epoch FROM time) * 1000000)::bigint, model, window_s, score, reason, modes "
    "FROM scores "
    "WHERE source = $1 "
    "AND time >= 'epoch'::timestamptz + $2 * interval '1 microsecond' "
    "AND time <= 'epoch'::timestamptz + $3 * interval '1 microsecond' "
    "AND ($4::text IS NULL OR model = $4) "
    "ORDER BY model, window_s, time";

constexpr const char* NEWEST =
    "SELECT src.id, (extract(epoch FROM newest.time) * 1000000)::bigint "
    "FROM sources src CROSS JOIN LATERAL "
    "(SELECT time FROM scores WHERE source = src.id ORDER BY time DESC LIMIT 1) newest "
    "ORDER BY src.id";

constexpr const char* LATEST =
    "SELECT DISTINCT ON (model, window_s) "
    "(extract(epoch FROM time) * 1000000)::bigint, model, window_s, score, reason, modes "
    "FROM scores "
    "WHERE source = $1 "
    "AND time > 'epoch'::timestamptz + $2 * interval '1 microsecond' - interval '1 day' "
    "ORDER BY model, window_s, time DESC";

constexpr const char* EVENTS =
    "SELECT id, label, (extract(epoch FROM starts) * 1000000)::bigint, "
    "(extract(epoch FROM ends) * 1000000)::bigint, description, reference "
    "FROM events ORDER BY starts";

constexpr std::array<std::pair<const char*, const char*>, 11> STATEMENTS{{
    {"to_us", TO_US},
    {"sources", SOURCES},
    {"rate_hz", RATE_HZ},
    {"last_alert", LAST_ALERT},
    {"last_ack", LAST_ACK},
    {"add_ack", ADD_ACK},
    {"last_power", LAST_POWER},
    {"last_vrms", LAST_VRMS},
    {"samples", SAMPLES},
    {"has_1s", HAS_1S},
    {"scores", SCORES},
}};

constexpr std::array<std::pair<const char*, const char*>, 3> MORE_STATEMENTS{{
    {"newest", NEWEST},
    {"latest", LATEST},
    {"events", EVENTS},
}};

using Params = std::span<const std::optional<std::string>>;
using Param = std::optional<std::string>;

std::string trimmed(const char* message) {
    std::string s = message != nullptr ? message : "";
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
    return s;
}

std::string real(double x) { return foreshock::json_number(x); }

std::string real_us(std::int64_t us) { return real(static_cast<double>(us)); }

std::string array_literal(std::span<const std::string> items) {
    std::string out = "{";
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out.push_back(',');
        out.push_back('"');
        for (char c : items[i]) {
            if (c == '"' || c == '\\') out.push_back('\\');
            out.push_back(c);
        }
        out.push_back('"');
    }
    out.push_back('}');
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

std::string text_cell(const PgResult& r, int row, int col) { return cell(r, row, col); }

std::optional<std::string> opt_text(const PgResult& r, int row, int col) {
    if (null(r, row, col)) return std::nullopt;
    return text_cell(r, row, col);
}

std::optional<double> opt_double(const PgResult& r, int row, int col) {
    if (null(r, row, col)) return std::nullopt;
    return double_cell(r, row, col);
}

std::optional<float> opt_float(const PgResult& r, int row, int col) {
    if (null(r, row, col)) return std::nullopt;
    return float_cell(r, row, col);
}

std::optional<std::int64_t> opt_int(const PgResult& r, int row, int col) {
    if (null(r, row, col)) return std::nullopt;
    return int_cell(r, row, col);
}

std::size_t rows(const PgResult& r) { return static_cast<std::size_t>(PQntuples(r.get())); }

int at(std::size_t i) { return static_cast<int>(i); }

Score score_row(const PgResult& r, int i) {
    Score s;
    s.t_us = int_cell(r, i, 0);
    s.model = text_cell(r, i, 1);
    s.window_s = static_cast<std::int32_t>(int_cell(r, i, 2));
    s.score = float_cell(r, i, 3);
    s.reason = text_cell(r, i, 4);
    s.modes = parse_jsonb(cell(r, i, 5));
    return s;
}

bool has_nul(const Param& p) { return p && p->find('\0') != std::string::npos; }

std::int64_t wrap_add(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) + static_cast<std::uint64_t>(b));
}

std::int64_t wrap_sub(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) - static_cast<std::uint64_t>(b));
}

std::int64_t wrap_mul(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) * static_cast<std::uint64_t>(b));
}

std::int64_t saturate(double x) {
    if (std::isnan(x)) return 0;
    if (x >= 9223372036854775808.0) return std::numeric_limits<std::int64_t>::max();
    if (x <= -9223372036854775808.0) return std::numeric_limits<std::int64_t>::min();
    return static_cast<std::int64_t>(x);
}

}

Db::Db(std::string url) : url_(std::move(url)) { open(); }

void Db::open() {
    PgConn conn(PQconnectdb(url_.c_str()));
    if (!conn || PQstatus(conn.get()) != CONNECTION_OK) {
        std::string message = conn ? trimmed(PQerrorMessage(conn.get())) : "out of memory";
        throw std::runtime_error("cannot connect to the database: " + message);
    }
    auto prepare = [&conn](const auto& list) {
        for (const auto& [name, sql] : list) {
            PgResult r(PQprepare(conn.get(), name, sql, 0, nullptr));
            if (!r || PQresultStatus(r.get()) != PGRES_COMMAND_OK) {
                throw std::runtime_error("db error: " + trimmed(PQerrorMessage(conn.get())));
            }
        }
    };
    prepare(STATEMENTS);
    prepare(MORE_STATEMENTS);
    conn_ = std::move(conn);
}

PgResult Db::check(PgResult r) {
    ExecStatusType status = r ? PQresultStatus(r.get()) : PGRES_FATAL_ERROR;
    if (status == PGRES_TUPLES_OK || status == PGRES_COMMAND_OK) return r;
    const char* state = r ? PQresultErrorField(r.get(), PG_DIAG_SQLSTATE) : nullptr;
    std::string message = trimmed(PQerrorMessage(conn_.get()));
    if (state != nullptr) throw DbError("db error: " + message);
    throw std::runtime_error("db error: " + message);
}

PgResult Db::exec(const char* statement, Params params) {
    std::vector<const char*> values;
    values.reserve(params.size());
    for (const auto& p : params) {
        if (has_nul(p))
            throw DbError("db error: invalid byte sequence for encoding \"UTF8\": 0x00");
        values.push_back(p ? p->c_str() : nullptr);
    }
    if (PQstatus(conn_.get()) != CONNECTION_OK) open();
    return check(PgResult(PQexecPrepared(conn_.get(), statement, static_cast<int>(values.size()),
                                         values.data(), nullptr, nullptr, 0)));
}

PgResult Db::exec_sql(const char* sql, Params params) {
    std::vector<const char*> values;
    values.reserve(params.size());
    for (const auto& p : params) {
        if (has_nul(p))
            throw DbError("db error: invalid byte sequence for encoding \"UTF8\": 0x00");
        values.push_back(p ? p->c_str() : nullptr);
    }
    if (PQstatus(conn_.get()) != CONNECTION_OK) open();
    return check(PgResult(PQexecParams(conn_.get(), sql, static_cast<int>(values.size()), nullptr,
                                       values.data(), nullptr, nullptr, 0)));
}

std::optional<std::int64_t> Db::to_us(std::string_view time) {
    std::lock_guard lock(mutex_);
    std::array<Param, 1> p{std::string(time)};
    try {
        PgResult r = exec("to_us", p);
        return int_cell(r, 0, 0);
    } catch (const DbError&) {
        return std::nullopt;
    }
}

std::vector<Source> Db::sources() {
    std::lock_guard lock(mutex_);
    PgResult r = exec("sources", {});
    std::vector<Source> out;
    out.reserve(rows(r));
    for (int i = 0; i < at(rows(r)); ++i) {
        Source s;
        s.id = text_cell(r, i, 0);
        s.kind = text_cell(r, i, 1);
        s.region = opt_text(r, i, 2);
        s.lat = opt_double(r, i, 3);
        s.lon = opt_double(r, i, 4);
        s.rate_hz = opt_float(r, i, 5);
        s.licence = opt_text(r, i, 6);
        s.last_seen_us = opt_int(r, i, 7);
        s.name = opt_text(r, i, 8);
        out.push_back(std::move(s));
    }
    return out;
}

std::optional<double> Db::rate_hz(std::string_view source) {
    std::lock_guard lock(mutex_);
    std::array<Param, 1> p{std::string(source)};
    PgResult r = exec("rate_hz", p);
    if (rows(r) == 0) return std::nullopt;
    if (null(r, 0, 0)) return 1.0;
    return static_cast<double>(float_cell(r, 0, 0));
}

Series Db::samples(std::string_view source, std::int64_t from_us, std::int64_t to_us,
                   std::int64_t bucket_us) {
    std::lock_guard lock(mutex_);
    bool has_1s = false;
    if (bucket_us % 1'000'000 == 0) {
        PgResult h = exec("has_1s", {});
        if (rows(h) != 1) throw std::runtime_error("query returned an unexpected number of rows");
        has_1s = std::string_view(cell(h, 0, 0)) == "t";
    }
    std::array<Param, 4> p{std::string(source), real_us(from_us), real_us(to_us),
                           real_us(bucket_us)};
    PgResult r = has_1s ? exec_sql(SAMPLES_1S, p) : exec("samples", p);
    Series s;
    s.bucket_us = bucket_us;
    for (int i = 0; i < at(rows(r)); ++i) {
        s.t_us.push_back(int_cell(r, i, 0));
        s.hz.push_back(opt_double(r, i, 1));
        s.vrms.push_back(opt_double(r, i, 2));
    }
    return s;
}

std::vector<Score> Db::scores(std::string_view source, std::int64_t from_us, std::int64_t to_us,
                              std::optional<std::string_view> model) {
    std::lock_guard lock(mutex_);
    std::array<Param, 4> p{std::string(source), real_us(from_us), real_us(to_us),
                           model ? Param(std::string(*model)) : Param()};
    PgResult r = exec("scores", p);
    std::vector<Score> out;
    out.reserve(rows(r));
    for (int i = 0; i < at(rows(r)); ++i) out.push_back(score_row(r, i));
    return out;
}

std::vector<Latest> Db::latest() {
    std::lock_guard lock(mutex_);
    return latest_locked();
}

std::vector<Latest> Db::latest_locked() {
    std::vector<Latest> out;
    PgResult newest = exec("newest", {});
    for (int n = 0; n < at(rows(newest)); ++n) {
        std::string source = text_cell(newest, n, 0);
        std::int64_t t_us = int_cell(newest, n, 1);
        std::array<Param, 2> p{source, real_us(t_us)};
        PgResult r = exec("latest", p);
        for (int i = 0; i < at(rows(r)); ++i) out.push_back(Latest{source, score_row(r, i)});
    }
    return out;
}

std::optional<std::pair<std::int64_t, float>> Db::last_alert(std::string_view source,
                                                             std::span<const std::string> models) {
    std::lock_guard lock(mutex_);
    std::array<Param, 2> p{std::string(source), array_literal(models)};
    PgResult r = exec("last_alert", p);
    if (rows(r) == 0) return std::nullopt;
    return std::make_pair(int_cell(r, 0, 0), float_cell(r, 0, 1));
}

std::optional<std::pair<std::string, std::int64_t>> Db::last_ack(
    std::string_view source, std::span<const std::string> models) {
    std::lock_guard lock(mutex_);
    std::array<Param, 2> p{std::string(source), array_literal(models)};
    PgResult r = exec("last_ack", p);
    if (rows(r) == 0) return std::nullopt;
    return std::make_pair(text_cell(r, 0, 0), int_cell(r, 0, 1));
}

bool Db::add_ack(std::string_view source, std::string_view name) {
    std::lock_guard lock(mutex_);
    std::array<Param, 2> p{std::string(source), std::string(name)};
    PgResult r = exec("add_ack", p);
    return std::string_view(PQcmdTuples(r.get())) == "1";
}

std::pair<std::optional<float>, std::vector<Power>> Db::power(std::string_view source) {
    std::lock_guard lock(mutex_);
    std::array<Param, 1> p{std::string(source)};
    PgResult v = exec("last_vrms", p);
    std::optional<float> vrms;
    if (rows(v) > 0) vrms = opt_float(v, 0, 0);
    PgResult r = exec("last_power", p);
    std::vector<Power> out;
    for (int i = 0; i < at(rows(r)); ++i) {
        Power w;
        w.kind = text_cell(r, i, 0);
        w.starts_us = int_cell(r, i, 1);
        w.ends_us = int_cell(r, i, 2);
        w.value = opt_float(r, i, 3);
        w.cause = opt_text(r, i, 4);
        out.push_back(std::move(w));
    }
    return {vrms, std::move(out)};
}

std::vector<Event> Db::events() {
    std::lock_guard lock(mutex_);
    PgResult r = exec("events", {});
    std::vector<Event> out;
    out.reserve(rows(r));
    for (int i = 0; i < at(rows(r)); ++i) {
        out.push_back(Event{text_cell(r, i, 0), text_cell(r, i, 1), int_cell(r, i, 2),
                            int_cell(r, i, 3), text_cell(r, i, 4), text_cell(r, i, 5)});
    }
    return out;
}

std::int64_t bucket_us(std::int64_t from_us, std::int64_t to_us, double rate_hz,
                       std::uint32_t points) {
    std::int64_t sample = saturate(std::fmax(std::round(1e6 / rate_hz), 1.0));
    std::int64_t span = std::max<std::int64_t>(wrap_sub(to_us, from_us), 0);
    std::int64_t wanted =
        std::max<std::int64_t>(span / std::clamp<std::int64_t>(points, 1, MAX_POINTS), 1);
    return wrap_mul(wrap_sub(wrap_add(wanted, sample), 1) / sample, sample);
}

}
