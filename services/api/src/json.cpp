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

nlohmann::json parse_jsonb(std::string_view text) {
    constexpr int max_depth = 128;
    const nlohmann::json::parser_callback_t limit_depth =
        [](int depth, nlohmann::json::parse_event_t, nlohmann::json&) {
            if (depth + 1 >= max_depth)
                throw std::runtime_error("db error: invalid json: too deep");
            return true;
        };
    try {
        return nlohmann::json::parse(text.begin(), text.end(), limit_depth);
    } catch (const nlohmann::json::exception& e) {
        throw std::runtime_error(std::string("db error: invalid json: ") + e.what());
    }
}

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
