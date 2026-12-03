#include "notify.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <array>
#include <memory>
#include <mutex>
#include <stdexcept>

#include "json.hpp"
#include "text.hpp"

namespace api {
namespace {

std::int64_t wrap_sub(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) - static_cast<std::uint64_t>(b));
}

std::string whole(float v) { return fixed(static_cast<double>(v), 0); }

struct CurlDelete {
    void operator()(CURL* c) const { curl_easy_cleanup(c); }
};

struct SlistDelete {
    void operator()(curl_slist* l) const { curl_slist_free_all(l); }
};

std::size_t discard(char*, std::size_t size, std::size_t count, void*) { return size * count; }

void curl_start() {
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

std::string limits() { return whole(V_LOW) + "–" + whole(V_HIGH) + " V"; }

}

std::optional<Topic> parse_topic(std::string_view s, std::string& error) {
    std::string_view t = trim_unicode(s);
    if (t == "instability") return Topic::Instability;
    if (t == "power") return Topic::Power;
    if (t == "voltage") return Topic::Voltage;
    if (t == "gap") return Topic::Gap;
    if (t == "silent") return Topic::Silent;
    error = "unknown notification " + std::string(t) +
            "; use instability, power, voltage, gap or silent";
    return std::nullopt;
}

std::set<Topic> defaults(Profile profile) {
    if (profile == Profile::Home) return {Topic::Power, Topic::Voltage};
    return {Topic::Instability, Topic::Power, Topic::Voltage, Topic::Gap, Topic::Silent};
}

std::set<Topic> parse_topics(std::string_view list) {
    std::set<Topic> out;
    std::size_t pos = 0;
    while (pos <= list.size()) {
        std::size_t comma = list.find(',', pos);
        std::string_view part =
            list.substr(pos, comma == std::string_view::npos ? comma : comma - pos);
        if (!trim_unicode(part).empty()) {
            std::string error;
            auto topic = parse_topic(part, error);
            if (!topic) throw std::runtime_error(error);
            out.insert(*topic);
        }
        if (comma == std::string_view::npos) break;
        pos = comma + 1;
    }
    return out;
}

std::vector<Notice> Watcher::step(std::span<const Card> cards, Lang lang,
                                  const std::set<Topic>& topics) {
    bool pt = lang == Lang::Pt;
    std::vector<Notice> out;
    for (const Card& c : cards) {
        const std::string& id = c.source->id;
        std::string name = c.source->name ? *c.source->name : id;
        if (c.source->kind == "simulation") name += pt ? " (simulação)" : " (simulation)";
        bool alert = c.state == State::Alert;
        bool was = false;
        if (auto it = state_.find(id); it != state_.end()) was = it->second;
        state_[id] = alert;
        if (seeded_ && alert && !was && c.top != nullptr) {
            const Latest& t = *c.top;
            out.push_back(Notice{Topic::Instability,
                                 pt ? "Instabilidade em " + name : "Instability at " + name,
                                 std::string(plain(lang, t)) + " " + (pt ? "Risco" : "Risk") + " " +
                                     whole(t.score.score) + " (" + whole(ALERT_AT) + ").",
                                 5});
        }
        bool silent = c.state == State::Silent;
        was = false;
        if (auto it = silent_.find(id); it != silent_.end()) was = it->second;
        silent_[id] = silent;
        if (seeded_ && silent && !was) {
            out.push_back(
                Notice{Topic::Silent, pt ? name + " sem dados" : "No data from " + name,
                       pt ? "Nada recebido há 2 minutos: sem energia, sem ligação ou avariado."
                          : "Nothing received for 2 minutes: no power, no connection or faulty.",
                       4});
        }
        for (const Power& p : c.power) {
            auto key = std::make_pair(id, p.kind);
            std::optional<std::int64_t> seen;
            if (auto it = power_.find(key); it != power_.end()) seen = it->second;
            power_[key] = p.starts_us;
            if (!seeded_ || (seen && *seen >= p.starts_us)) {
                if (seen) power_[key] = std::max(*seen, p.starts_us);
                continue;
            }
            std::string long_ = span(lang, wrap_sub(p.ends_us, p.starts_us));
            const std::optional<std::string>& cause = p.cause;
            if (p.kind == "voltage") {
                std::string v = p.value ? whole(*p.value) + " V, " : std::string();
                out.push_back(Notice{
                    Topic::Voltage,
                    pt ? "Tensão fora dos limites em " + name : "Voltage out of limits at " + name,
                    pt ? cat({v, "durante ", long_, " (limites ", limits(), ")."})
                       : cat({v, "for ", long_, " (limits ", limits(), ")."}),
                    4});
            } else if (cause == "connection" && pt) {
                out.push_back(Notice{
                    Topic::Gap, "Falha de dados em " + name,
                    "Durante " + long_ + "; o sensor ficou ligado e perdeu-se a ligação.", 3});
            } else if (cause == "connection") {
                out.push_back(Notice{
                    Topic::Gap, "Data gap at " + name,
                    "For " + long_ + "; the sensor stayed on and the connection was lost.", 3});
            } else if (pt) {
                out.push_back(
                    Notice{Topic::Power, "Corte de energia em " + name,
                           cause ? "Durante " + long_ + "; a energia voltou."
                                 : "Durante " + long_ +
                                       " (corte de energia ou da ligação); os dados voltaram.",
                           4});
            } else {
                out.push_back(
                    Notice{Topic::Power, "Power cut at " + name,
                           cause ? "For " + long_ + "; power is back."
                                 : "For " + long_ + " (power or connection cut); data is back.",
                           4});
            }
        }
    }
    seeded_ = true;
    std::erase_if(out, [&topics](const Notice& n) { return !topics.contains(n.topic); });
    return out;
}

Ntfy Ntfy::create(std::string_view url, std::optional<std::string> token) {
    while (!url.empty() && url.back() == '/') url.remove_suffix(1);
    std::size_t slash = url.rfind('/');
    if (slash != std::string_view::npos) {
        std::string_view base = url.substr(0, slash);
        std::string_view topic = url.substr(slash + 1);
        if (base.find("://") != std::string_view::npos && !base.empty() && base.back() != '/' &&
            !topic.empty()) {
            return Ntfy(std::string(base), std::string(topic), std::move(token));
        }
    }
    throw std::runtime_error("ntfy url must be https://server/topic, not " + std::string(url));
}

std::string Ntfy::body(const Notice& n) const {
    std::string out = "{\"message\":";
    append_string(out, n.message);
    out += ",\"priority\":" + std::to_string(n.priority) + ",\"tags\":[\"zap\"],\"title\":";
    append_string(out, n.title);
    out += ",\"topic\":";
    append_string(out, topic_);
    out.push_back('}');
    return out;
}

void Ntfy::send(const Notice& n) const {
    curl_start();
    std::unique_ptr<CURL, CurlDelete> easy(curl_easy_init());
    if (!easy) throw std::runtime_error("cannot start the HTTP client");
    std::string payload = body(n);
    std::unique_ptr<curl_slist, SlistDelete> headers;
    auto add = [&headers](const std::string& line) {
        curl_slist* old = headers.release();
        curl_slist* next = curl_slist_append(old, line.c_str());
        if (next == nullptr) {
            curl_slist_free_all(old);
            throw std::runtime_error("out of memory");
        }
        headers.reset(next);
    };
    add("Content-Type: application/json");
    add("Accept: */*");
    add("User-Agent:");
    add("Expect:");
    if (token_) add("Authorization: Bearer " + *token_);
    std::array<char, CURL_ERROR_SIZE> error{};
    CURL* h = easy.get();
    curl_easy_setopt(h, CURLOPT_URL, base_.c_str());
    curl_easy_setopt(h, CURLOPT_POST, 1L);
    curl_easy_setopt(h, CURLOPT_POSTFIELDS, payload.c_str());
    curl_easy_setopt(h, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(payload.size()));
    curl_easy_setopt(h, CURLOPT_HTTPHEADER, headers.get());
    curl_easy_setopt(h, CURLOPT_TIMEOUT, 10L);
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(h, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(h, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, discard);
    curl_easy_setopt(h, CURLOPT_ERRORBUFFER, error.data());
    CURLcode rc = curl_easy_perform(h);
    if (rc != CURLE_OK) {
        throw std::runtime_error(error[0] != '\0' ? std::string(error.data())
                                                  : std::string(curl_easy_strerror(rc)));
    }
}

}
