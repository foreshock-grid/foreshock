#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace foreshock {

std::string_view trim(std::string_view s);
std::optional<double> parse_double(std::string_view s);
std::optional<float> parse_float(std::string_view s);
std::optional<std::int64_t> parse_int(std::string_view s);

}
