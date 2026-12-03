#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "db.hpp"

namespace api {

inline constexpr float ALERT_AT = 60.0F;
inline constexpr std::int64_t STALE_US = 120'000'000;
inline constexpr std::uint32_t REFRESH_S = 10;
inline constexpr std::int64_t ALERT_DAYS = 30;
inline constexpr float V_LOW = 207.0F;
inline constexpr float V_HIGH = 253.0F;

enum class State : std::uint8_t { Normal, Alert, Silent, Waiting };

enum class Lang : std::uint8_t { En, Pt };

enum class Profile : std::uint8_t { Home, Business };

std::optional<Lang> parse_lang(std::string_view s);
std::optional<Profile> parse_profile(std::string_view s);
Lang pick_lang(std::optional<std::string_view> query,
               std::optional<std::string_view> accept_language);

struct Card {
    const Source* source = nullptr;
    const Latest* top = nullptr;
    State state = State::Waiting;
    std::optional<std::pair<std::int64_t, float>> last_alert;
    std::optional<float> vrms;
    std::vector<Power> power;
    std::optional<std::pair<std::string, std::int64_t>> ack;
};

std::vector<const Latest*> considered(std::span<const Latest> latest, std::string_view source);
const Latest* top(std::span<const Latest> latest, std::string_view source);
std::vector<Card> cards(std::span<const Source> sources, std::span<const Latest> latest,
                        std::int64_t now_us);
std::string span(Lang lang, std::int64_t us);
std::string ago(Lang lang, std::int64_t now_us, std::int64_t t_us);
const char* plain(Lang lang, const Latest& t);
std::string render(std::span<const Card> cards, std::int64_t now_us, Lang lang, Profile profile);
std::string ack_page(const Source& source, Lang lang);

}
