#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fetch {

struct Frequency {
    std::vector<double> unix_seconds;
    std::vector<std::optional<double>> hz;
};

std::optional<Frequency> parse_frequency(std::string_view json);
std::string to_csv(const Frequency& f);
std::string step_text(const Frequency& f);

}
