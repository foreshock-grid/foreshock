#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace ingest {

inline constexpr std::string_view TOPIC_PREFIX = "foreshock/v1/";
inline constexpr std::size_t MAX_CYCLES = 500;
inline constexpr std::int64_t MAX_AHEAD_US = 60'000'000;

enum class TopicKind : std::uint8_t { Cycles, Status };

struct Topic {
    TopicKind kind;
    std::string_view sensor;
    bool operator==(const Topic&) const = default;
};

struct Invalid {
    enum class Kind : std::uint8_t {
        Topic,
        Json,
        Empty,
        TooLong,
        LengthMismatch,
        TimeNotIncreasing,
        NotFinite,
        Ahead,
        Position
    };
    Kind kind;
    std::int64_t value = 0;
    std::string detail;

    std::string message() const;
    bool operator==(const Invalid& o) const { return kind == o.kind && value == o.value; }
};

template <typename T>
using Checked = std::variant<T, Invalid>;

Checked<Topic> parse_topic(std::string_view topic);
bool valid_sensor_id(std::string_view id);

struct Cycles {
    std::uint32_t seq = 0;
    std::vector<std::int64_t> t_us;
    std::vector<double> hz;
    std::vector<float> vrms;
    std::vector<std::uint8_t> q;

    static Checked<Cycles> parse(std::string_view payload);
    std::optional<Invalid> validate() const;
    std::optional<Invalid> check_clock(std::int64_t now_us) const;
    std::size_t size() const { return t_us.size(); }
};

struct Status {
    std::string fw;
    std::optional<double> lat;
    std::optional<double> lon;

    static Checked<Status> parse(std::string_view payload);
};

class SeqTracker {
  public:
    std::uint32_t lost_before(std::uint32_t seq);

  private:
    std::optional<std::uint32_t> last_;
};

}
