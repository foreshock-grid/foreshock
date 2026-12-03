#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace api {

struct HttpRequest {
    std::string method;
    std::string target;
    std::optional<std::string> accept_language;
    std::optional<std::string> sec_fetch_site;
    std::optional<std::string> content_type;
    std::optional<std::string> range;
    std::optional<std::string> if_modified_since;
    std::optional<std::string> if_unmodified_since;
    std::string body;
    bool body_too_large = false;
};

struct HttpResponse {
    int status = 200;
    std::optional<std::string> content_type;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
};

}
