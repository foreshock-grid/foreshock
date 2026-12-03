#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace engine {

inline constexpr std::uint32_t MIN_WINDOW_S = 300;
inline constexpr std::uint32_t MAX_WINDOW_S = 1200;

struct Sample {
    std::int64_t t_us = 0;
    std::optional<double> hz;
    std::optional<float> vrms;
    bool operator==(const Sample&) const = default;
};

struct Window {
    std::string source;
    std::int64_t end_us = 0;
    std::uint32_t window_s = 0;
    double rate_hz = 0.0;
    std::vector<double> hz;
    std::optional<std::vector<double>> vrms;
    bool operator==(const Window&) const = default;
};

enum class SkipKind : std::uint8_t { Uncovered, Gap };

struct Skip {
    SkipKind kind = SkipKind::Uncovered;
    std::int64_t after_us = 0;
    bool operator==(const Skip&) const = default;
    std::string to_string() const;
};

struct Cutter {
    std::uint32_t window_s = 0;
    double rate_hz = 0.0;
    std::int64_t max_gap_us = 0;

    std::size_t points() const;
    std::vector<std::int64_t> grid(std::int64_t end_us) const;
    std::variant<Window, Skip> cut(std::string_view source, std::span<const Sample> samples,
                                   std::int64_t end_us) const;
};

}
