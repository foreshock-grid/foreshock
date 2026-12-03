#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "db.hpp"
#include "http.hpp"
#include "status.hpp"

namespace api {

std::int64_t now_us();
void fill(Db& db, Profile profile, std::span<const Latest> latest, std::vector<Card>& cards);

class Api {
  public:
    Api(Db& db, Profile profile, std::optional<std::filesystem::path> dashboard)
        : db_(db), profile_(profile), dashboard_(std::move(dashboard)) {}

    HttpResponse handle(const HttpRequest& req);

  private:
    HttpResponse route(const HttpRequest& req);
    HttpResponse sources();
    HttpResponse samples(const std::string& query);
    HttpResponse scores(const std::string& query);
    HttpResponse latest();
    HttpResponse events();
    HttpResponse status(const HttpRequest& req, const std::string& query);
    HttpResponse ack(const HttpRequest& req);
    HttpResponse ack_form(const HttpRequest& req, const std::string& query);

    Db& db_;
    Profile profile_;
    std::optional<std::filesystem::path> dashboard_;
};

}
