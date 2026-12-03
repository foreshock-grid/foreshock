#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace api {

std::string_view trim_unicode(std::string_view s);
std::string from_utf8_lossy(std::string_view s);
bool valid_utf8(std::string_view s);
std::size_t count_chars(std::string_view s);
std::string fixed(double v, int precision);
std::string percent_decode(std::string_view s, bool plus_as_space);
std::string to_ascii_lower(std::string_view s);
std::string http_date(std::int64_t unix_seconds);
bool is_visible_ascii(std::string_view s);

using Pair = std::pair<std::string, std::string>;
std::vector<Pair> parse_urlencoded(std::string_view s);

enum class Field : std::uint8_t { Text, OptText, OptU32 };

struct Spec {
    const char* name;
    Field kind;
};

struct Bound {
    std::vector<std::optional<std::string>> values;
    std::optional<std::uint32_t> number;
    std::optional<std::string> error;

    std::string text(std::size_t i) const { return values.at(i).value_or(std::string()); }
};

Bound bind_fields(const std::vector<Pair>& pairs, std::span<const Spec> specs);
std::string cat(std::initializer_list<std::string_view> parts);

}
