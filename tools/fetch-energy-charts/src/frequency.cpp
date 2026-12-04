#include "frequency.hpp"

#include <algorithm>
#include <nlohmann/json.hpp>

#include "foreshock/number.hpp"

namespace fetch {
namespace {

using Json = nlohmann::json;

bool read_seconds(const Json& root, std::vector<double>& out) {
    auto it = root.find("unix_seconds");
    if (it == root.end() || it->is_null()) return true;
    if (!it->is_array()) return false;
    out.reserve(it->size());
    for (const Json& v : *it) {
        if (!v.is_number()) return false;
        out.push_back(v.get<double>());
    }
    return true;
}

bool read_hz(const Json& root, std::vector<std::optional<double>>& out) {
    auto it = root.find("data");
    if (it == root.end() || it->is_null()) return true;
    if (!it->is_array()) return false;
    out.reserve(it->size());
    for (const Json& v : *it) {
        if (v.is_number()) {
            out.emplace_back(v.get<double>());
        } else if (v.is_null()) {
            out.emplace_back(std::nullopt);
        } else {
            return false;
        }
    }
    return true;
}

}

std::optional<Frequency> parse_frequency(std::string_view json) {
    Json root = Json::parse(json, nullptr, false);
    if (root.is_discarded() || !root.is_object()) return std::nullopt;
    Frequency f;
    if (!read_seconds(root, f.unix_seconds) || !read_hz(root, f.hz)) return std::nullopt;
    return f;
}

std::string to_csv(const Frequency& f) {
    std::size_t rows = std::min(f.unix_seconds.size(), f.hz.size());
    std::string csv = "unix_seconds,hz\n";
    csv.reserve(rows * 24 + csv.size());
    for (std::size_t i = 0; i < rows; ++i) {
        foreshock::append_display(csv, f.unix_seconds[i]);
        csv.push_back(',');
        const std::optional<double>& hz = f.hz[i];
        if (hz.has_value()) foreshock::append_display(csv, hz.value());
        csv.push_back('\n');
    }
    return csv;
}

std::string step_text(const Frequency& f) {
    if (f.unix_seconds.size() < 2) return "None";
    std::string v = foreshock::display_number(f.unix_seconds[1] - f.unix_seconds[0]);
    if (v.find_first_of(".eEni") == std::string::npos) v += ".0";
    return "Some(" + v + ")";
}

}
