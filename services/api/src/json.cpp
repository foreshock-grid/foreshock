#include "json.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

#include "foreshock/number.hpp"
#include "text.hpp"

namespace api {
namespace {

void key(std::string& out, const char* name, bool first = false) {
    if (!first) out.push_back(',');
    out.push_back('"');
    out += name;
    out += "\":";
}

void append_int(std::string& out, std::int64_t v) { out += std::to_string(v); }

void append_uint(std::string& out, std::uint64_t v) { out += std::to_string(v); }

template <typename T, typename F>
void append_option(std::string& out, const std::optional<T>& v, F&& put) {
    if (v) {
        put(out, *v);
    } else {
        out += "null";
    }
}

void append_text(std::string& out, const std::optional<std::string>& v) {
    append_option(out, v, [](std::string& o, const std::string& s) { append_string(o, s); });
}

void append_f64(std::string& out, double v) { foreshock::append_json(out, v); }

void append_f32(std::string& out, float v) { foreshock::append_json(out, v); }

void append_score_fields(std::string& out, const Score& s, bool first) {
    key(out, "t_us", first);
    append_int(out, s.t_us);
    key(out, "model");
    append_string(out, s.model);
    key(out, "window_s");
    append_int(out, s.window_s);
    key(out, "score");
    append_f32(out, s.score);
    key(out, "reason");
    append_string(out, s.reason);
    key(out, "modes");
    append_value(out, s.modes);
}

const std::array<double, 309>& pow10_table() {
    static const std::array<double, 309> table = [] {
        std::array<double, 309> t{};
        for (std::size_t i = 0; i < t.size(); ++i) {
            std::string text = "1e" + std::to_string(i);
            t.at(i) = std::strtod(text.c_str(), nullptr);
        }
        return t;
    }();
    return table;
}

class SerdeParser {
  public:
    explicit SerdeParser(std::string_view text) : s_(text) {}

    nlohmann::json run() {
        if (!valid_utf8(s_)) fail("invalid unicode");
        nlohmann::json v = value();
        skip_space();
        if (i_ != s_.size()) fail("trailing characters");
        return v;
    }

  private:
    [[noreturn]] static void fail(const char* what) {
        throw std::runtime_error(std::string("db error: invalid json: ") + what);
    }

    bool more() const { return i_ < s_.size(); }
    char peek() const { return more() ? s_[i_] : '\0'; }

    void skip_space() {
        while (more() && (s_[i_] == ' ' || s_[i_] == '\n' || s_[i_] == '\t' || s_[i_] == '\r'))
            ++i_;
    }

    void expect(std::string_view word) {
        if (s_.substr(i_, word.size()) != word) fail("expected value");
        i_ += word.size();
    }

    nlohmann::json value() {
        skip_space();
        if (!more()) fail("eof");
        char c = s_[i_];
        if (c == 'n') {
            expect("null");
            return nullptr;
        }
        if (c == 't') {
            expect("true");
            return true;
        }
        if (c == 'f') {
            expect("false");
            return false;
        }
        if (c == '"') return string();
        if (c == '[' || c == '{') return container(c);
        if (c == '-' || (c >= '0' && c <= '9')) return number();
        fail("expected value");
    }

    nlohmann::json container(char open) {
        if (--remaining_ == 0) fail("recursion limit exceeded");
        ++i_;
        nlohmann::json out = open == '[' ? nlohmann::json::array() : nlohmann::json::object();
        skip_space();
        char close = open == '[' ? ']' : '}';
        if (peek() == close) {
            ++i_;
        } else {
            for (;;) {
                if (open == '[') {
                    out.push_back(value());
                } else {
                    skip_space();
                    if (peek() != '"') fail("key must be a string");
                    std::string key = string();
                    skip_space();
                    if (peek() != ':') fail("expected colon");
                    ++i_;
                    out[key] = value();
                }
                skip_space();
                char c = peek();
                if (c == ',') {
                    ++i_;
                } else if (c == close) {
                    ++i_;
                    break;
                } else {
                    fail("expected comma or end");
                }
            }
        }
        ++remaining_;
        return out;
    }

    std::uint32_t hex4() {
        if (i_ + 4 > s_.size()) fail("eof in escape");
        std::uint32_t v = 0;
        for (int k = 0; k < 4; ++k) {
            char c = s_[i_++];
            v <<= 4U;
            if (c >= '0' && c <= '9') {
                v |= static_cast<std::uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                v |= static_cast<std::uint32_t>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                v |= static_cast<std::uint32_t>(c - 'A' + 10);
            } else {
                fail("invalid escape");
            }
        }
        return v;
    }

    static void put(std::string& out, std::uint32_t c) {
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

    std::string string() {
        ++i_;
        std::string out;
        for (;;) {
            if (!more()) fail("eof in string");
            char c = s_[i_++];
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20) fail("control character in string");
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (!more()) fail("eof in string");
            char e = s_[i_++];
            switch (e) {
                case '"':
                case '\\':
                case '/':
                    out.push_back(e);
                    break;
                case 'b':
                    out.push_back('\b');
                    break;
                case 'f':
                    out.push_back('\f');
                    break;
                case 'n':
                    out.push_back('\n');
                    break;
                case 'r':
                    out.push_back('\r');
                    break;
                case 't':
                    out.push_back('\t');
                    break;
                case 'u': {
                    std::uint32_t n = hex4();
                    if (n >= 0xD800 && n <= 0xDBFF) {
                        if (s_.substr(i_, 2) != "\\u") fail("lone leading surrogate");
                        i_ += 2;
                        std::uint32_t m = hex4();
                        if (m < 0xDC00 || m > 0xDFFF) fail("lone leading surrogate");
                        n = 0x10000 + (((n - 0xD800) << 10U) | (m - 0xDC00));
                    } else if (n >= 0xDC00 && n <= 0xDFFF) {
                        fail("lone trailing surrogate");
                    }
                    put(out, n);
                    break;
                }
                default:
                    fail("invalid escape");
            }
        }
    }

    double from_parts(bool positive, std::uint64_t significand, std::int32_t exponent) {
        auto f = static_cast<double>(significand);
        const auto& pow = pow10_table();
        for (;;) {
            std::uint64_t magnitude =
                exponent < 0 ? 0 - static_cast<std::uint64_t>(static_cast<std::int64_t>(exponent))
                             : static_cast<std::uint64_t>(exponent);
            if (magnitude < pow.size()) {
                double p = pow.at(static_cast<std::size_t>(magnitude));
                if (exponent >= 0) {
                    f *= p;
                    if (std::isinf(f)) fail("number out of range");
                } else {
                    f /= p;
                }
                break;
            }
            if (f == 0.0) break;
            if (exponent >= 0) fail("number out of range");
            f /= 1e308;
            exponent += 308;
        }
        return positive ? f : -f;
    }

    double exponent_part(bool positive, std::uint64_t significand, std::int32_t starting) {
        ++i_;
        bool positive_exp = true;
        if (peek() == '+') {
            ++i_;
        } else if (peek() == '-') {
            ++i_;
            positive_exp = false;
        }
        if (!more()) fail("eof");
        char next = s_[i_++];
        if (next < '0' || next > '9') fail("invalid number");
        std::int32_t exp = next - '0';
        while (peek() >= '0' && peek() <= '9') {
            std::int32_t digit = s_[i_++] - '0';
            if (exp > (INT32_MAX - digit) / 10) {
                while (peek() >= '0' && peek() <= '9') ++i_;
                if (significand != 0 && positive_exp) fail("number out of range");
                return positive ? 0.0 : -0.0;
            }
            exp = exp * 10 + digit;
        }
        std::int64_t total = positive_exp ? static_cast<std::int64_t>(starting) + exp
                                          : static_cast<std::int64_t>(starting) - exp;
        total = std::clamp<std::int64_t>(total, INT32_MIN, INT32_MAX);
        return from_parts(positive, significand, static_cast<std::int32_t>(total));
    }

    double decimal(bool positive, std::uint64_t significand, std::int32_t exponent_before) {
        ++i_;
        std::int32_t after = 0;
        bool digits = false;
        while (peek() >= '0' && peek() <= '9') {
            auto digit = static_cast<std::uint64_t>(s_[i_] - '0');
            if (significand > (UINT64_MAX - digit) / 10) {
                while (peek() >= '0' && peek() <= '9') ++i_;
                std::int32_t exponent = exponent_before + after;
                if (peek() == 'e' || peek() == 'E')
                    return exponent_part(positive, significand, exponent);
                return from_parts(positive, significand, exponent);
            }
            ++i_;
            digits = true;
            significand = significand * 10 + digit;
            --after;
        }
        if (!digits) fail("invalid number");
        std::int32_t exponent = exponent_before + after;
        if (peek() == 'e' || peek() == 'E') return exponent_part(positive, significand, exponent);
        return from_parts(positive, significand, exponent);
    }

    nlohmann::json number() {
        bool positive = true;
        if (peek() == '-') {
            positive = false;
            ++i_;
        }
        if (!more()) fail("eof");
        std::uint64_t significand = 0;
        char first = s_[i_];
        if (first == '0') {
            ++i_;
            if (peek() >= '0' && peek() <= '9') fail("invalid number");
        } else if (first >= '1' && first <= '9') {
            while (peek() >= '0' && peek() <= '9') {
                auto digit = static_cast<std::uint64_t>(s_[i_] - '0');
                if (significand > (UINT64_MAX - digit) / 10) {
                    std::int32_t exponent = 0;
                    for (;;) {
                        char c = peek();
                        if (c >= '0' && c <= '9') {
                            ++i_;
                            ++exponent;
                        } else if (c == '.') {
                            return decimal(positive, significand, exponent);
                        } else if (c == 'e' || c == 'E') {
                            return exponent_part(positive, significand, exponent);
                        } else {
                            return from_parts(positive, significand, exponent);
                        }
                    }
                }
                ++i_;
                significand = significand * 10 + digit;
            }
        } else {
            fail("invalid number");
        }
        if (peek() == '.') return decimal(positive, significand, 0);
        if (peek() == 'e' || peek() == 'E') return exponent_part(positive, significand, 0);
        if (positive) return significand;
        auto negated = static_cast<std::int64_t>(0 - significand);
        if (negated >= 0) return -static_cast<double>(significand);
        return negated;
    }

    std::string_view s_;
    std::size_t i_ = 0;
    int remaining_ = 128;
};

template <typename T, typename F>
std::string array_of(const std::vector<T>& items, F&& put) {
    std::string out = "[";
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out.push_back(',');
        put(out, items[i]);
    }
    out.push_back(']');
    return out;
}

}

nlohmann::json parse_jsonb(std::string_view text) { return SerdeParser(text).run(); }

void append_string(std::string& out, std::string_view s) {
    out.push_back('"');
    for (char c : s) {
        auto b = static_cast<unsigned char>(c);
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            case '\b':
                out += "\\b";
                break;
            case '\f':
                out += "\\f";
                break;
            default:
                if (b < 0x20) {
                    std::array<char, 8> buffer{};
                    std::snprintf(buffer.data(), buffer.size(), "\\u%04x", b);
                    out += buffer.data();
                } else {
                    out.push_back(c);
                }
        }
    }
    out.push_back('"');
}

void append_value(std::string& out, const nlohmann::json& v) {
    switch (v.type()) {
        case nlohmann::json::value_t::null:
            out += "null";
            break;
        case nlohmann::json::value_t::boolean:
            out += v.get<bool>() ? "true" : "false";
            break;
        case nlohmann::json::value_t::number_integer:
            append_int(out, v.get<std::int64_t>());
            break;
        case nlohmann::json::value_t::number_unsigned:
            append_uint(out, v.get<std::uint64_t>());
            break;
        case nlohmann::json::value_t::number_float:
            append_f64(out, v.get<double>());
            break;
        case nlohmann::json::value_t::string:
            append_string(out, v.get_ref<const std::string&>());
            break;
        case nlohmann::json::value_t::array: {
            out.push_back('[');
            bool first = true;
            for (const auto& item : v) {
                if (!first) out.push_back(',');
                first = false;
                append_value(out, item);
            }
            out.push_back(']');
            break;
        }
        case nlohmann::json::value_t::object: {
            out.push_back('{');
            bool first = true;
            for (const auto& [name, item] : v.items()) {
                if (!first) out.push_back(',');
                first = false;
                append_string(out, name);
                out.push_back(':');
                append_value(out, item);
            }
            out.push_back('}');
            break;
        }
        default:
            out += "null";
    }
}

std::string sources_json(const std::vector<Source>& sources) {
    return array_of(sources, [](std::string& out, const Source& s) {
        out.push_back('{');
        key(out, "id", true);
        append_string(out, s.id);
        key(out, "name");
        append_text(out, s.name);
        key(out, "kind");
        append_string(out, s.kind);
        key(out, "region");
        append_text(out, s.region);
        key(out, "lat");
        append_option(out, s.lat, append_f64);
        key(out, "lon");
        append_option(out, s.lon, append_f64);
        key(out, "rate_hz");
        append_option(out, s.rate_hz, append_f32);
        key(out, "licence");
        append_text(out, s.licence);
        key(out, "last_seen_us");
        append_option(out, s.last_seen_us, append_int);
        out.push_back('}');
    });
}

std::string series_json(const Series& series) {
    std::string out = "{";
    key(out, "bucket_us", true);
    append_int(out, series.bucket_us);
    key(out, "t_us");
    out += array_of(series.t_us, append_int);
    key(out, "hz");
    out += array_of(series.hz, [](std::string& o, const std::optional<double>& v) {
        append_option(o, v, append_f64);
    });
    key(out, "vrms");
    out += array_of(series.vrms, [](std::string& o, const std::optional<double>& v) {
        append_option(o, v, append_f64);
    });
    out.push_back('}');
    return out;
}

std::string scores_json(const std::vector<Score>& scores) {
    return array_of(scores, [](std::string& out, const Score& s) {
        out.push_back('{');
        append_score_fields(out, s, true);
        out.push_back('}');
    });
}

std::string latest_json(const std::vector<Latest>& latest) {
    return array_of(latest, [](std::string& out, const Latest& l) {
        out.push_back('{');
        key(out, "source", true);
        append_string(out, l.source);
        append_score_fields(out, l.score, false);
        out.push_back('}');
    });
}

std::string events_json(const std::vector<Event>& events) {
    return array_of(events, [](std::string& out, const Event& e) {
        out.push_back('{');
        key(out, "id", true);
        append_string(out, e.id);
        key(out, "label");
        append_string(out, e.label);
        key(out, "starts_us");
        append_int(out, e.starts_us);
        key(out, "ends_us");
        append_int(out, e.ends_us);
        key(out, "description");
        append_string(out, e.description);
        key(out, "reference");
        append_string(out, e.reference);
        out.push_back('}');
    });
}

}
