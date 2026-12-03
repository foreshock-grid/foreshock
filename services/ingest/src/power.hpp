#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "message.hpp"

namespace ingest {

inline constexpr std::int64_t GAP_US = 10'000'000;
inline constexpr float V_LOW = 207.0F;
inline constexpr float V_HIGH = 253.0F;
inline constexpr float NOMINAL_V = 230.0F;
inline constexpr std::int64_t MIN_EXCURSION_US = 1'000'000;

enum class Kind : std::uint8_t { Interruption, Voltage };
enum class Cause : std::uint8_t { Power, Connection };

std::string_view as_str(Kind k);
std::string_view as_str(Cause c);

struct PowerEvent {
    Kind kind = Kind::Interruption;
    std::int64_t starts_us = 0;
    std::int64_t ends_us = 0;
    std::optional<float> value;
    std::optional<Cause> cause;
    bool operator==(const PowerEvent&) const = default;
};

class Watch {
  public:
    bool is_seeded() const { return seeded_; }
    void seed(std::optional<std::int64_t> last_us, std::optional<std::uint32_t> last_seq);
    std::optional<std::uint32_t> last_seq() const { return last_seq_; }
    std::vector<PowerEvent> feed(const Cycles& c);

  private:
    struct Excursion {
        std::int64_t starts_us;
        float worst;
    };
    void close(std::int64_t ends_us, std::vector<PowerEvent>& out);

    bool seeded_ = false;
    std::optional<std::int64_t> last_us_;
    std::optional<std::uint32_t> last_seq_;
    std::optional<Excursion> excursion_;
};

}
