#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace sensor_sim {

inline constexpr std::size_t MAX_BATCH = 500;
inline constexpr std::uint8_t AVERAGED = 8;
inline constexpr double NOMINAL_HZ = 50.0;
inline constexpr double TRIGGER_HZ = 0.1;
inline constexpr float TRIGGER_VRMS_LOW = 207.0F;
inline constexpr float TRIGGER_VRMS_HIGH = 253.0F;

template <typename T>
using Parsed = std::variant<T, std::string>;

struct Series {
    double t0 = 0.0;
    double step = 0.0;
    std::vector<double> hz;

    static Parsed<Series> from_csv(std::string_view text);
    double end() const;
    double at(double t) const;
};

struct Injected {
    double hz = 0.0;
    double damping = 0.0;
    double amplitude_hz = 0.0;
    double from = 0.0;
    double to = 0.0;

    static Parsed<Injected> parse(std::string_view s);
};

struct Ramp {
    double to_v = 0.0;
    double from = 0.0;
    double to = 0.0;

    static Parsed<Ramp> parse(std::string_view s);
    double level(double base, double t) const;
};

class Rng {
  public:
    explicit Rng(std::uint64_t seed);
    double gauss();

  private:
    double uniform();
    std::uint64_t state_;
};

struct Settings {
    double noise_hz = 0.0;
    double vrms = 230.0;
    double vrms_noise = 0.0;
    std::optional<Ramp> ramp;
    std::vector<Injected> modes;
    std::uint64_t seed = 1;
};

struct Cycle {
    std::int64_t t_us = 0;
    double hz = 0.0;
    float vrms = 0.0F;
    std::uint8_t q = 0;
};

struct Batch {
    std::uint32_t seq = 0;
    std::vector<std::int64_t> t_us;
    std::vector<double> hz;
    std::vector<float> vrms;
    std::vector<std::uint8_t> q;
};

std::vector<Cycle> cycles(const Series& series, const Settings& s);
std::vector<Cycle> per_second(std::span<const Cycle> cycles);
bool triggers(const Cycle& c);
std::vector<Cycle> summary(std::span<const Cycle> cycles, std::int64_t before_s,
                           std::int64_t after_s);
std::vector<Batch> batches(std::span<const Cycle> cycles, std::int64_t batch_s);
std::string to_json(const Batch& b);
bool valid_sensor(std::string_view id);

}
