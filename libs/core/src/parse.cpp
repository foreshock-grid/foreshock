#include "foreshock/parse.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <limits>
#include <system_error>

namespace foreshock {
namespace {

bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

bool equals_folded(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == y;
           });
}

template <typename T>
std::optional<T> parse_real(std::string_view s) {
    bool negative = false;
    if (!s.empty() && (s.front() == '+' || s.front() == '-')) {
        negative = s.front() == '-';
        s.remove_prefix(1);
    }
    if (s.empty()) return std::nullopt;
    constexpr std::array special{std::string_view{"inf"}, std::string_view{"infinity"},
                                 std::string_view{"nan"}};
    for (std::string_view word : special) {
        if (equals_folded(s, word)) {
            T v = word == "nan" ? std::numeric_limits<T>::quiet_NaN()
                                : std::numeric_limits<T>::infinity();
            return negative ? -v : v;
        }
    }
    if (s.front() == '-' || s.front() == '+') return std::nullopt;
    T value = 0;
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (end != s.data() + s.size()) return std::nullopt;
    if (ec == std::errc::result_out_of_range) {
        value = (s.find_first_of("eE") != std::string_view::npos &&
                 s.find("e-") == std::string_view::npos && s.find("E-") == std::string_view::npos)
                    ? std::numeric_limits<T>::infinity()
                    : T{0};
    } else if (ec != std::errc{}) {
        return std::nullopt;
    }
    return negative ? -value : value;
}

}

std::string_view trim(std::string_view s) {
    while (!s.empty() && is_space(s.front())) s.remove_prefix(1);
    while (!s.empty() && is_space(s.back())) s.remove_suffix(1);
    return s;
}

std::optional<double> parse_double(std::string_view s) { return parse_real<double>(s); }

std::optional<float> parse_float(std::string_view s) { return parse_real<float>(s); }

std::optional<std::int64_t> parse_int(std::string_view s) {
    if (!s.empty() && s.front() == '+') s.remove_prefix(1);
    std::int64_t value = 0;
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (ec != std::errc{} || end != s.data() + s.size() || s.empty()) return std::nullopt;
    return value;
}

}
