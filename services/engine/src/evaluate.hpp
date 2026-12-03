#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace engine {

struct Point {
    std::int64_t t_us = 0;
    float score = 0.0F;
    bool operator==(const Point&) const = default;
};

enum class Label : std::uint8_t { Instability, Normal };

std::optional<Label> parse_label(std::string_view label);

struct Case {
    std::string event;
    std::string source;
    Label label = Label::Normal;
    std::int64_t starts_us = 0;
    std::int64_t ends_us = 0;
    std::int64_t window_us = 0;
    std::vector<Point> points;
};

struct InstabilityOutcome {
    std::optional<std::int64_t> first_alarm_us;
    std::optional<double> lead_s;
    bool at_start = false;
    bool operator==(const InstabilityOutcome&) const = default;
};

struct NormalOutcome {
    std::size_t alarms = 0;
    double scored_s = 0.0;
    bool operator==(const NormalOutcome&) const = default;
};

using Outcome = std::variant<InstabilityOutcome, NormalOutcome>;

inline constexpr double MONTH_S = 30.0 * 86'400.0;

struct Summary {
    float threshold = 0.0F;
    std::size_t detected = 0;
    std::size_t instability = 0;
    std::optional<double> median_lead_s;
    std::size_t false_alarms = 0;
    double normal_s = 0.0;

    std::optional<double> false_alarms_per_month() const;
};

std::vector<std::int64_t> onsets(std::span<const Point> points, float threshold);
std::int64_t covered_us(std::span<const Point> points, std::int64_t window_us,
                        std::int64_t starts_us, std::int64_t ends_us);
Outcome assess(const Case& c, float threshold);
Summary summarise(std::span<const Case> cases, float threshold);
std::optional<double> median(std::span<double> v);

}
