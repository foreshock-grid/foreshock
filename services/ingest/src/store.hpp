#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "foreshock/pg.hpp"
#include "message.hpp"
#include "power.hpp"

namespace ingest {

using foreshock::PgConn;
using foreshock::PgResult;

class Store {
  public:
    static Store connect(const std::string& url);

    std::optional<std::int64_t> last_sample_us(std::string_view sensor);
    std::optional<std::uint32_t> last_seq(std::string_view sensor);
    std::uint64_t write_cycles(std::string_view sensor, const Cycles& c,
                               std::span<const PowerEvent> events,
                               std::optional<std::uint32_t> last_seq);
    void write_status(std::string_view sensor, const Status& s);
    bool is_closed() const;

  private:
    explicit Store(PgConn conn) : conn_(std::move(conn)) {}
    PgResult exec(const char* statement, std::span<const std::optional<std::string>> params,
                  ExecStatusType expected);
    void command(const char* sql);

    PgConn conn_;
};

}
