#include "text.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace api {
namespace {

bool is_white_space(std::uint32_t c) {
    return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0x85 || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F ||
           c == 0x205F || c == 0x3000;
}

struct Decoded {
    std::uint32_t code = 0;
    std::size_t length = 1;
    bool valid = true;
};

bool is_continuation(unsigned char b) { return b >= 0x80 && b <= 0xBF; }

Decoded decode_at(std::string_view s, std::size_t i) {
    auto at = [&s](std::size_t k) { return static_cast<unsigned char>(s[k]); };
    unsigned char b0 = at(i);
    if (b0 < 0x80) return Decoded{b0, 1, true};
    std::size_t need = 0;
    unsigned char lo = 0x80;
    unsigned char hi = 0xBF;
    std::uint32_t code = 0;
    if (b0 >= 0xC2 && b0 <= 0xDF) {
        need = 1;
        code = b0 & 0x1FU;
    } else if (b0 >= 0xE0 && b0 <= 0xEF) {
        need = 2;
        code = b0 & 0x0FU;
        if (b0 == 0xE0) lo = 0xA0;
        if (b0 == 0xED) hi = 0x9F;
    } else if (b0 >= 0xF0 && b0 <= 0xF4) {
        need = 3;
        code = b0 & 0x07U;
        if (b0 == 0xF0) lo = 0x90;
        if (b0 == 0xF4) hi = 0x8F;
    } else {
        return Decoded{0xFFFD, 1, false};
    }
    std::size_t used = 1;
    for (std::size_t k = 1; k <= need; ++k) {
        if (i + k >= s.size()) return Decoded{0xFFFD, used, false};
        unsigned char b = at(i + k);
        bool ok = k == 1 ? (b >= lo && b <= hi) : is_continuation(b);
        if (!ok) return Decoded{0xFFFD, used, false};
        code = (code << 6U) | (b & 0x3FU);
        ++used;
    }
    return Decoded{code, used, true};
}

void append_code(std::string& out, std::uint32_t c) {
    if (c < 0x80) {
        out.push_back(static_cast<char>(c));
    } else if (c < 0x800) {
        out.push_back(static_cast<char>(0xC0U | (c >> 6U)));
        out.push_back(static_cast<char>(0x80U | (c & 0x3FU)));
    } else if (c < 0x10000) {
        out.push_back(static_cast<char>(0xE0U | (c >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((c >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (c & 0x3FU)));
    } else {
        out.push_back(static_cast<char>(0xF0U | (c >> 18U)));
        out.push_back(static_cast<char>(0x80U | ((c >> 12U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((c >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (c & 0x3FU)));
    }
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string u32_error(std::string_view s) {
    if (s.empty()) return "cannot parse integer from empty string";
    std::size_t i = 0;
    if (s[0] == '+') {
        if (s.size() == 1) return "invalid digit found in string";
        i = 1;
    } else if (s[0] == '-' && s.size() == 1) {
        return "invalid digit found in string";
    }
    std::uint64_t value = 0;
    for (; i < s.size(); ++i) {
        value *= 10;
        if (value > 0xFFFFFFFFULL) return "number too large to fit in target type";
        if (s[i] < '0' || s[i] > '9') return "invalid digit found in string";
        value += static_cast<std::uint64_t>(s[i] - '0');
        if (value > 0xFFFFFFFFULL) return "number too large to fit in target type";
    }
    return {};
}

}

std::string_view trim_unicode(std::string_view s) {
    std::size_t begin = 0;
    while (begin < s.size()) {
        Decoded d = decode_at(s, begin);
        if (!d.valid || !is_white_space(d.code)) break;
        begin += d.length;
    }
    std::size_t end = s.size();
    while (end > begin) {
        std::size_t start = end - 1;
        while (start > begin && is_continuation(static_cast<unsigned char>(s[start]))) --start;
        Decoded d = decode_at(s.substr(0, end), start);
        if (!d.valid || d.length != end - start || !is_white_space(d.code)) break;
        end = start;
    }
    return s.substr(begin, end - begin);
}

std::string from_utf8_lossy(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    std::size_t i = 0;
    while (i < s.size()) {
        Decoded d = decode_at(s, i);
        if (d.valid && d.length == 1) {
            out.push_back(s[i]);
        } else {
            append_code(out, d.code);
        }
        i += d.length;
    }
    return out;
}

bool valid_utf8(std::string_view s) {
    std::size_t i = 0;
    while (i < s.size()) {
        Decoded d = decode_at(s, i);
        if (!d.valid) return false;
        i += d.length;
    }
    return true;
}

std::size_t count_chars(std::string_view s) {
    std::size_t n = 0;
    std::size_t i = 0;
    while (i < s.size()) {
        i += decode_at(s, i).length;
        ++n;
    }
    return n;
}

std::string fixed(double v, int precision) {
    if (std::isnan(v)) return "NaN";
    if (std::isinf(v)) return v < 0 ? "-inf" : "inf";
    std::array<char, 400> buffer{};
    int n = std::snprintf(buffer.data(), buffer.size(), "%.*f", precision, v);
    if (n < 0) return {};
    return std::string(buffer.data(), std::min(static_cast<std::size_t>(n), buffer.size() - 1));
}

std::string percent_decode(std::string_view s, bool plus_as_space) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '+' && plus_as_space) {
            out.push_back(' ');
        } else if (c == '%' && i + 2 < s.size() && hex_value(s[i + 1]) >= 0 &&
                   hex_value(s[i + 2]) >= 0) {
            out.push_back(static_cast<char>(hex_value(s[i + 1]) * 16 + hex_value(s[i + 2])));
            i += 2;
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::string to_ascii_lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

bool is_visible_ascii(std::string_view s) {
    for (char c : s) {
        auto b = static_cast<unsigned char>(c);
        if (!((b >= 32 && b <= 126) || b == '\t')) return false;
    }
    return true;
}

std::vector<Pair> parse_urlencoded(std::string_view s) {
    std::vector<Pair> out;
    std::size_t pos = 0;
    while (pos <= s.size()) {
        std::size_t amp = s.find('&', pos);
        std::string_view part = s.substr(pos, amp == std::string_view::npos ? amp : amp - pos);
        if (!part.empty()) {
            std::size_t eq = part.find('=');
            std::string_view name = part.substr(0, eq);
            std::string_view value =
                eq == std::string_view::npos ? std::string_view{} : part.substr(eq + 1);
            out.emplace_back(from_utf8_lossy(percent_decode(name, true)),
                             from_utf8_lossy(percent_decode(value, true)));
        }
        if (amp == std::string_view::npos) break;
        pos = amp + 1;
    }
    return out;
}

std::string cat(std::initializer_list<std::string_view> parts) {
    std::string out;
    for (std::string_view p : parts) out += p;
    return out;
}

Bound bind_fields(const std::vector<Pair>& pairs, std::span<const Spec> specs) {
    Bound b;
    b.values.resize(specs.size());
    for (const auto& [key, value] : pairs) {
        for (std::size_t i = 0; i < specs.size(); ++i) {
            if (key != specs[i].name) continue;
            if (b.values[i]) {
                b.error = std::string("duplicate field `") + specs[i].name + "`";
                return b;
            }
            if (specs[i].kind == Field::OptU32) {
                std::string problem = u32_error(value);
                if (!problem.empty()) {
                    b.error = std::string(specs[i].name) + ": " + problem;
                    return b;
                }
                b.number = static_cast<std::uint32_t>(std::stoull(value));
            }
            b.values[i] = value;
            break;
        }
    }
    for (std::size_t i = 0; i < specs.size(); ++i) {
        if (specs[i].kind == Field::Text && !b.values[i]) {
            b.error = std::string("missing field `") + specs[i].name + "`";
            return b;
        }
    }
    return b;
}

std::string http_date(std::int64_t unix_seconds) {
    std::time_t t = static_cast<std::time_t>(unix_seconds);
    std::tm tm{};
    gmtime_r(&t, &tm);
    std::array<char, 64> buffer{};
    std::size_t n = std::strftime(buffer.data(), buffer.size(), "%a, %d %b %Y %H:%M:%S GMT", &tm);
    return std::string(buffer.data(), n);
}

}
