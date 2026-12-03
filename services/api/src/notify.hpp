#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "status.hpp"

namespace api {

enum class Topic : std::uint8_t { Instability, Power, Voltage, Gap, Silent };

std::optional<Topic> parse_topic(std::string_view s, std::string& error);
std::set<Topic> defaults(Profile profile);
std::set<Topic> parse_topics(std::string_view list);

struct Notice {
    Topic topic = Topic::Instability;
    std::string title;
    std::string message;
    std::uint8_t priority = 0;

    bool operator==(const Notice&) const = default;
};

class Watcher {
  public:
    std::vector<Notice> step(std::span<const Card> cards, Lang lang, const std::set<Topic>& topics);

  private:
    bool seeded_ = false;
    std::map<std::string, bool> state_;
    std::map<std::string, bool> silent_;
    std::map<std::pair<std::string, std::string>, std::int64_t> power_;
};

class Ntfy {
  public:
    static Ntfy create(std::string_view url, std::optional<std::string> token);
    void send(const Notice& n) const;
    std::string body(const Notice& n) const;

  private:
    Ntfy(std::string base, std::string topic, std::optional<std::string> token)
        : base_(std::move(base)), topic_(std::move(topic)), token_(std::move(token)) {}

    std::string base_;
    std::string topic_;
    std::optional<std::string> token_;
};

}
