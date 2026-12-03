#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "db.hpp"

namespace api {

void append_string(std::string& out, std::string_view s);
void append_value(std::string& out, const nlohmann::json& v);
nlohmann::json parse_jsonb(std::string_view text);
std::string sources_json(const std::vector<Source>& sources);
std::string series_json(const Series& series);
std::string scores_json(const std::vector<Score>& scores);
std::string latest_json(const std::vector<Latest>& latest);
std::string events_json(const std::vector<Event>& events);

}
