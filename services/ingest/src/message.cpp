#include "message.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <nlohmann/json.hpp>
#include <set>
#include <utility>

namespace ingest {
namespace {

using Json = nlohmann::json;

Invalid json_error(std::string detail) {
    return Invalid{Invalid::Kind::Json, 0, std::move(detail)};
}

std::optional<Json> parse_object(std::string_view payload,
                                 std::initializer_list<std::string_view> known,
                                 std::string& error) {
    std::set<std::string> seen;
    bool duplicate = false;
    auto callback = [&](int depth, Json::parse_event_t event, Json& parsed) {
        if (depth == 1 && event == Json::parse_event_t::key) {
            const auto& key = parsed.get_ref<const std::string&>();
            bool is_known = std::find(known.begin(), known.end(), key) != known.end();
            if (is_known && !seen.insert(key).second) duplicate = true;
        }
        return true;
    };
    Json value = Json::parse(payload.begin(), payload.end(), callback, false);
    if (value.is_discarded()) {
        error = "invalid JSON";
        return std::nullopt;
    }
    if (!value.is_object()) {
        error = "expected an object";
        return std::nullopt;
    }
    if (duplicate) {
        error = "duplicate field";
        return std::nullopt;
    }
    return std::optional<Json>(std::in_place, std::move(value));
}

template <typename T>
std::optional<T> as_integer(const Json& v) {
    if (v.is_number_unsigned()) {
        auto x = v.get<std::uint64_t>();
        if (x <= static_cast<std::uint64_t>(std::numeric_limits<T>::max()))
            return static_cast<T>(x);
        return std::nullopt;
    }
    if (v.is_number_integer()) {
        auto x = v.get<std::int64_t>();
        if (x >= static_cast<std::int64_t>(std::numeric_limits<T>::min()) &&
            (x < 0 || static_cast<std::uint64_t>(x) <=
                          static_cast<std::uint64_t>(std::numeric_limits<T>::max()))) {
            return static_cast<T>(x);
        }
    }
    return std::nullopt;
}

std::optional<double> as_double(const Json& v) {
    if (v.is_number_float()) return v.get<double>();
    if (v.is_number_unsigned()) return static_cast<double>(v.get<std::uint64_t>());
    if (v.is_number_integer()) return static_cast<double>(v.get<std::int64_t>());
    return std::nullopt;
}

template <typename T, typename Convert>
bool read_array(const Json& object, const char* key, std::vector<T>& out, Convert convert,
                std::string& error) {
    auto it = object.find(key);
    if (it == object.end()) {
        error = std::string("missing field `") + key + "`";
        return false;
    }
    if (!it->is_array()) {
        error = std::string("invalid type for `") + key + "`, expected an array";
        return false;
    }
    out.reserve(it->size());
    for (const Json& item : *it) {
        std::optional<T> v = convert(item);
        if (!v) {
            error = std::string("invalid value in `") + key + "`";
            return false;
        }
        out.push_back(*v);
    }
    return true;
}

}

std::string Invalid::message() const {
    char buffer[160];
    switch (kind) {
        case Kind::Topic:
            return "topic is not foreshock/v1/<sensor>/(cycles|status)";
        case Kind::Json:
            return "payload is not valid JSON for this topic: " + detail;
        case Kind::Empty:
            return "batch is empty";
        case Kind::TooLong:
            return "batch has " + std::to_string(value) + " cycles, more than " +
                   std::to_string(MAX_CYCLES);
        case Kind::LengthMismatch:
            return "t_us, hz, vrms and q differ in length";
        case Kind::TimeNotIncreasing:
            return "t_us is not strictly increasing at " + std::to_string(value);
        case Kind::NotFinite:
            return "hz or vrms is not finite at " + std::to_string(value);
        case Kind::Ahead:
            std::snprintf(buffer, sizeof buffer,
                          "last t_us is %.1f s ahead of this box's clock, more than %lld s",
                          static_cast<double>(value) / 1e6,
                          static_cast<long long>(MAX_AHEAD_US / 1'000'000));
            return buffer;
        case Kind::Position:
            return "lat or lon out of range";
    }
    return "invalid message";
}

bool valid_sensor_id(std::string_view id) {
    return !id.empty() && id.size() <= 32 && id.front() != '-' &&
           std::all_of(id.begin(), id.end(), [](char c) {
               return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
           });
}

Checked<Topic> parse_topic(std::string_view topic) {
    Invalid bad{Invalid::Kind::Topic, 0, {}};
    if (!topic.starts_with(TOPIC_PREFIX)) return bad;
    std::string_view rest = topic.substr(TOPIC_PREFIX.size());
    std::size_t slash = rest.find('/');
    if (slash == std::string_view::npos) return bad;
    std::string_view sensor = rest.substr(0, slash);
    std::string_view kind = rest.substr(slash + 1);
    if (!valid_sensor_id(sensor)) return bad;
    if (kind == "cycles") return Topic{TopicKind::Cycles, sensor};
    if (kind == "status") return Topic{TopicKind::Status, sensor};
    return bad;
}

Checked<Cycles> Cycles::parse(std::string_view payload) {
    std::string error;
    auto object = parse_object(payload, {"seq", "t_us", "hz", "vrms", "q"}, error);
    if (!object) return json_error(error);
    for (const auto& item : object->items()) {
        const std::string& k = item.key();
        if (k != "seq" && k != "t_us" && k != "hz" && k != "vrms" && k != "q") {
            return json_error("unknown field `" + k + "`");
        }
    }
    Cycles c;
    auto seq = object->find("seq");
    if (seq == object->end()) return json_error("missing field `seq`");
    auto seq_value = as_integer<std::uint32_t>(*seq);
    if (!seq_value) return json_error("invalid value for `seq`");
    c.seq = *seq_value;
    bool ok = read_array(*object, "t_us", c.t_us, as_integer<std::int64_t>, error) &&
              read_array(*object, "hz", c.hz, as_double, error) &&
              read_array(
                  *object, "vrms", c.vrms,
                  [](const Json& v) -> std::optional<float> {
                      auto d = as_double(v);
                      if (!d) return std::nullopt;
                      if (std::fabs(*d) > static_cast<double>(std::numeric_limits<float>::max())) {
                          return std::copysign(std::numeric_limits<float>::infinity(),
                                               static_cast<float>(std::signbit(*d) ? -1 : 1));
                      }
                      return static_cast<float>(*d);
                  },
                  error) &&
              read_array(*object, "q", c.q, as_integer<std::uint8_t>, error);
    if (!ok) return json_error(error);
    if (auto invalid = c.validate()) return *invalid;
    return c;
}

std::optional<Invalid> Cycles::validate() const {
    std::size_t n = t_us.size();
    if (n == 0) return Invalid{Invalid::Kind::Empty, 0, {}};
    if (n > MAX_CYCLES) return Invalid{Invalid::Kind::TooLong, static_cast<std::int64_t>(n), {}};
    if (hz.size() != n || vrms.size() != n || q.size() != n) {
        return Invalid{Invalid::Kind::LengthMismatch, 0, {}};
    }
    for (std::size_t i = 1; i < n; ++i) {
        if (t_us[i] <= t_us[i - 1]) {
            return Invalid{Invalid::Kind::TimeNotIncreasing, static_cast<std::int64_t>(i), {}};
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        if (!std::isfinite(hz[i]) || !std::isfinite(vrms[i])) {
            return Invalid{Invalid::Kind::NotFinite, static_cast<std::int64_t>(i), {}};
        }
    }
    return std::nullopt;
}

std::optional<Invalid> Cycles::check_clock(std::int64_t now_us) const {
    if (t_us.empty()) return std::nullopt;
    std::int64_t t = t_us.back();
    std::int64_t ahead = 0;
    if (__builtin_sub_overflow(t, now_us, &ahead)) {
        ahead = now_us < 0 ? std::numeric_limits<std::int64_t>::max()
                           : std::numeric_limits<std::int64_t>::min();
    }
    if (ahead > MAX_AHEAD_US) return Invalid{Invalid::Kind::Ahead, ahead, {}};
    return std::nullopt;
}

Checked<Status> Status::parse(std::string_view payload) {
    std::string error;
    auto object = parse_object(payload, {"fw", "lat", "lon"}, error);
    if (!object) return json_error(error);
    Status s;
    auto fw = object->find("fw");
    if (fw == object->end()) return json_error("missing field `fw`");
    if (!fw->is_string()) return json_error("invalid type for `fw`, expected a string");
    s.fw = fw->get<std::string>();
    for (const char* key : {"lat", "lon"}) {
        auto it = object->find(key);
        std::optional<double> value;
        if (it != object->end() && !it->is_null()) {
            value = as_double(*it);
            if (!value) return json_error(std::string("invalid type for `") + key + "`");
        }
        (std::string_view(key) == "lat" ? s.lat : s.lon) = value;
    }
    bool lat_ok = !s.lat || (*s.lat >= -90.0 && *s.lat <= 90.0);
    bool lon_ok = !s.lon || (*s.lon >= -180.0 && *s.lon <= 180.0);
    if (!lat_ok || !lon_ok) return Invalid{Invalid::Kind::Position, 0, {}};
    return s;
}

std::uint32_t SeqTracker::lost_before(std::uint32_t seq) {
    std::uint32_t lost = last_ ? seq - *last_ - 1U : 0U;
    last_ = seq;
    return lost > std::numeric_limits<std::uint32_t>::max() / 2 ? 0U : lost;
}

}
