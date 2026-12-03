#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "http.hpp"

namespace api {

struct RangeSpec {
    std::uint64_t start = 0;
    std::uint64_t end = 0;
};

std::string http_date(std::int64_t unix_seconds);
std::optional<std::int64_t> parse_http_date(std::string_view s);
std::string mime_for(std::string_view file_name);
std::optional<std::filesystem::path> dir_path(const std::filesystem::path& base,
                                              std::string_view raw_path);
std::optional<RangeSpec> parse_range(std::string_view header, std::uint64_t size, bool& multiple);
HttpResponse serve_dir(const std::filesystem::path& dir, const HttpRequest& req);

}
