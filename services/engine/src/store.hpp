#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "evaluate.hpp"
#include "foreshock/pg.hpp"
#include "model.hpp"
#include "window.hpp"

namespace engine {

using foreshock::PgConn;
using foreshock::PgResult;

struct Event {
    std::string id;
    std::string label;
    std::int64_t starts_us = 0;
    std::int64_t ends_us = 0;
};

class Store {
  public:
    static Store connect(const std::string& url);

    std::int64_t to_us(std::string_view time);
    double rate_hz(std::string_view source);
    std::vector<Sample> samples(std::string_view source, std::int64_t from_us, std::int64_t to_us);
    std::vector<Sample> samples_after(std::string_view source, std::int64_t after_us);
    std::optional<std::int64_t> latest_us(std::string_view source);
    std::vector<std::pair<std::string, double>> live_sensors();
    std::vector<Event> events();
    std::vector<std::string> sampled_sources(std::int64_t from_us, std::int64_t to_us);
    std::vector<std::pair<std::string, Point>> event_scores(std::string_view model,
                                                            std::uint32_t window_s,
                                                            std::int64_t from_us,
                                                            std::int64_t to_us);
    void write_score(std::string_view source, std::string_view model, std::uint32_t window_s,
                     std::int64_t end_us, const Assessment& a);

  private:
    explicit Store(PgConn conn) : conn_(std::move(conn)) {}
    PgResult exec(const char* statement, std::span<const std::optional<std::string>> params,
                  ExecStatusType expected);

    PgConn conn_;
};

}
