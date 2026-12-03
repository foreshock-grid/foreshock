#pragma once

#include <cstdint>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "foreshock/pg.hpp"

namespace api {

using foreshock::PgConn;
using foreshock::PgResult;

inline constexpr std::uint32_t MAX_POINTS = 10'000;

struct Source {
    std::string id;
    std::optional<std::string> name;
    std::string kind;
    std::optional<std::string> region;
    std::optional<double> lat;
    std::optional<double> lon;
    std::optional<float> rate_hz;
    std::optional<std::string> licence;
    std::optional<std::int64_t> last_seen_us;
};

struct Series {
    std::int64_t bucket_us = 0;
    std::vector<std::int64_t> t_us;
    std::vector<std::optional<double>> hz;
    std::vector<std::optional<double>> vrms;
};

struct Score {
    std::int64_t t_us = 0;
    std::string model;
    std::int32_t window_s = 0;
    float score = 0.0F;
    std::string reason;
    nlohmann::json modes;
};

struct Latest {
    std::string source;
    Score score;
};

struct Power {
    std::string kind;
    std::int64_t starts_us = 0;
    std::int64_t ends_us = 0;
    std::optional<float> value;
    std::optional<std::string> cause;
};

struct Event {
    std::string id;
    std::string label;
    std::int64_t starts_us = 0;
    std::int64_t ends_us = 0;
    std::string description;
    std::string reference;
};

class DbError : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

class Db {
  public:
    explicit Db(std::string url);

    std::optional<std::int64_t> to_us(std::string_view time);
    std::vector<Source> sources();
    std::optional<double> rate_hz(std::string_view source);
    Series samples(std::string_view source, std::int64_t from_us, std::int64_t to_us,
                   std::int64_t bucket_us);
    std::vector<Score> scores(std::string_view source, std::int64_t from_us, std::int64_t to_us,
                              std::optional<std::string_view> model);
    std::vector<Latest> latest();
    std::optional<std::pair<std::int64_t, float>> last_alert(std::string_view source,
                                                             std::span<const std::string> models);
    std::optional<std::pair<std::string, std::int64_t>> last_ack(
        std::string_view source, std::span<const std::string> models);
    bool add_ack(std::string_view source, std::string_view name);
    std::pair<std::optional<float>, std::vector<Power>> power(std::string_view source);
    std::vector<Event> events();

  private:
    using Params = std::span<const std::optional<std::string>>;

    void open();
    PgResult exec(const char* statement, Params params);
    PgResult exec_sql(const char* sql, Params params);
    PgResult check(PgResult r);
    std::vector<Latest> latest_locked();

    std::string url_;
    std::mutex mutex_;
    PgConn conn_;
};

std::int64_t bucket_us(std::int64_t from_us, std::int64_t to_us, double rate_hz,
                       std::uint32_t points);

}
