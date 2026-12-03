#include "routes.hpp"

#include <array>
#include <chrono>
#include <cstdio>
#include <exception>
#include <stdexcept>

#include "files.hpp"
#include "json.hpp"
#include "text.hpp"

namespace api {
namespace {

class ApiError : public std::runtime_error {
  public:
    ApiError(int status, std::string message)
        : std::runtime_error("api error"), status_(status), message_(std::move(message)) {}
    int status() const { return status_; }
    const std::string& message() const { return message_; }

  private:
    int status_;
    std::string message_;
};

constexpr std::size_t BODY_LIMIT = static_cast<std::size_t>(2) * 1024 * 1024;

HttpResponse text(int status, std::string body) {
    HttpResponse r;
    r.status = status;
    r.content_type = "text/plain; charset=utf-8";
    r.body = std::move(body);
    return r;
}

HttpResponse json(std::string body) {
    HttpResponse r;
    r.content_type = "application/json";
    r.body = std::move(body);
    return r;
}

HttpResponse html(std::string body) {
    HttpResponse r;
    r.content_type = "text/html; charset=utf-8";
    r.body = std::move(body);
    return r;
}

HttpResponse failure(const ApiError& e) { return text(e.status(), e.message()); }

std::string query_of(std::string_view target) {
    std::size_t q = target.find('?');
    return q == std::string_view::npos ? std::string() : std::string(target.substr(q + 1));
}

std::string path_of(std::string_view target) {
    return std::string(target.substr(0, target.find('?')));
}

struct Range {
    std::string source;
    std::string from;
    std::string to;
    std::uint32_t points = 2000;
    std::optional<std::string> model;
};

constexpr std::array<Spec, 5> RANGE_FIELDS{{{"source", Field::Text},
                                            {"from", Field::Text},
                                            {"to", Field::Text},
                                            {"points", Field::OptU32},
                                            {"model", Field::OptText}}};

constexpr std::array<Spec, 1> LANG_FIELDS{{{"lang", Field::OptText}}};

constexpr std::array<Spec, 3> ACK_FIELDS{
    {{"source", Field::Text}, {"name", Field::Text}, {"lang", Field::OptText}}};

constexpr std::array<Spec, 2> ACK_FORM_FIELDS{{{"source", Field::Text}, {"lang", Field::OptText}}};

Range read_range(const std::string& query) {
    Bound b = bind_fields(parse_urlencoded(query), RANGE_FIELDS);
    if (b.error) throw ApiError(400, "Failed to deserialize query string: " + *b.error);
    Range r;
    r.source = b.text(0);
    r.from = b.text(1);
    r.to = b.text(2);
    r.points = b.number.value_or(r.points);
    r.model = b.values.at(4);
    return r;
}

std::optional<std::string> lang_query(const std::string& query) {
    Bound b = bind_fields(parse_urlencoded(query), LANG_FIELDS);
    if (b.error) throw ApiError(400, "Failed to deserialize query string: " + *b.error);
    return b.values.at(0);
}

std::pair<std::int64_t, std::int64_t> range_us(Db& db, const Range& r) {
    auto from = db.to_us(r.from);
    if (!from) throw ApiError(400, "not a time: " + r.from);
    auto to = db.to_us(r.to);
    if (!to) throw ApiError(400, "not a time: " + r.to);
    if (*to < *from) throw ApiError(400, "to is before from");
    return {*from, *to};
}

std::optional<std::string_view> view(const std::optional<std::string>& s) {
    if (!s) return std::nullopt;
    return std::string_view(*s);
}

std::optional<std::string> visible(const std::optional<std::string>& s) {
    if (s && is_visible_ascii(*s)) return s;
    return std::nullopt;
}

Lang language(const std::optional<std::string>& query, const HttpRequest& req) {
    std::optional<std::string> header = visible(req.accept_language);
    return pick_lang(view(query), view(header));
}

}

std::int64_t now_us() {
    return std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

void fill(Db& db, Profile profile, std::span<const Latest> latest, std::vector<Card>& cards) {
    for (Card& c : cards) {
        const std::string& id = c.source->id;
        std::vector<std::string> models;
        for (const Latest* l : considered(latest, id)) models.push_back(l->score.model);
        if (!models.empty()) c.last_alert = db.last_alert(id, models);
        auto [vrms, power] = db.power(id);
        c.vrms = vrms;
        c.power = std::move(power);
        if (profile == Profile::Business && c.state == State::Alert) {
            std::vector<std::string> alerting;
            for (const Latest* l : considered(latest, id)) {
                if (l->score.score >= ALERT_AT) alerting.push_back(l->score.model);
            }
            c.ack = db.last_ack(id, alerting);
        }
    }
}

HttpResponse Api::handle(const HttpRequest& req) {
    try {
        return route(req);
    } catch (const ApiError& e) {
        return failure(e);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "api: %s\n", e.what());
        return text(500, "database error");
    }
}

HttpResponse Api::route(const HttpRequest& req) {
    std::string path = path_of(req.target);
    std::string query = query_of(req.target);
    bool read = req.method == "GET" || req.method == "HEAD";
    auto only_get = [&](auto&& handler) {
        if (read) return handler();
        HttpResponse r;
        r.status = 405;
        r.headers.emplace_back("allow", "GET,HEAD");
        return r;
    };
    if (path == "/api/sources") return only_get([&] { return sources(); });
    if (path == "/api/samples") return only_get([&] { return samples(query); });
    if (path == "/api/scores") return only_get([&] { return scores(query); });
    if (path == "/api/latest") return only_get([&] { return latest(); });
    if (path == "/api/events") return only_get([&] { return events(); });
    if (path == "/status") return only_get([&] { return status(req, query); });
    if (path == "/status/ack") {
        if (read) return ack_form(req, query);
        if (req.method == "POST") return ack(req);
        HttpResponse r;
        r.status = 405;
        r.headers.emplace_back("allow", "GET,HEAD,POST");
        return r;
    }
    if (dashboard_) return serve_dir(*dashboard_, req);
    HttpResponse r;
    r.status = 404;
    return r;
}

HttpResponse Api::sources() { return json(sources_json(db_.sources())); }

HttpResponse Api::samples(const std::string& query) {
    Range r = read_range(query);
    auto rate = db_.rate_hz(r.source);
    if (!rate) throw ApiError(404, "unknown source " + r.source);
    auto [from, to] = range_us(db_, r);
    std::int64_t bucket = bucket_us(from, to, *rate, r.points);
    return json(series_json(db_.samples(r.source, from, to, bucket)));
}

HttpResponse Api::scores(const std::string& query) {
    Range r = read_range(query);
    if (!db_.rate_hz(r.source)) throw ApiError(404, "unknown source " + r.source);
    auto [from, to] = range_us(db_, r);
    return json(scores_json(db_.scores(r.source, from, to, view(r.model))));
}

HttpResponse Api::latest() { return json(latest_json(db_.latest())); }

HttpResponse Api::events() { return json(events_json(db_.events())); }

HttpResponse Api::status(const HttpRequest& req, const std::string& query) {
    std::optional<std::string> lang_text = lang_query(query);
    std::vector<Source> sources = db_.sources();
    std::vector<Latest> latest = db_.latest();
    std::int64_t now = now_us();
    std::vector<Card> cs = cards(sources, latest, now);
    fill(db_, profile_, latest, cs);
    return html(render(cs, now, language(lang_text, req), profile_));
}

HttpResponse Api::ack(const HttpRequest& req) {
    if (!req.content_type || !req.content_type->starts_with("application/x-www-form-urlencoded")) {
        throw ApiError(415,
                       "Form requests must have `Content-Type: application/x-www-form-urlencoded`");
    }
    if (req.body_too_large || req.body.size() > BODY_LIMIT) {
        throw ApiError(413, "Failed to buffer the request body: length limit exceeded");
    }
    Bound b = bind_fields(parse_urlencoded(req.body), ACK_FIELDS);
    if (b.error) throw ApiError(422, "Failed to deserialize form body: " + *b.error);
    if (profile_ != Profile::Business) {
        throw ApiError(404, "acknowledgement is off in the home profile");
    }
    if (req.sec_fetch_site && visible(req.sec_fetch_site) && *req.sec_fetch_site == "cross-site") {
        throw ApiError(403, "cross-site request");
    }
    std::string name_text = b.text(1);
    std::string_view name = trim_unicode(name_text);
    if (name.empty() || count_chars(name) > 40) {
        throw ApiError(400, "name must be 1 to 40 characters");
    }
    if (!db_.add_ack(b.text(0), name)) throw ApiError(404, "unknown source " + b.text(0));
    const char* to = "/status";
    if (b.values.at(2) == "pt") {
        to = "/status?lang=pt";
    } else if (b.values.at(2) == "en") {
        to = "/status?lang=en";
    }
    HttpResponse r;
    r.status = 303;
    r.headers.emplace_back("location", to);
    return r;
}

HttpResponse Api::ack_form(const HttpRequest& req, const std::string& query) {
    Bound b = bind_fields(parse_urlencoded(query), ACK_FORM_FIELDS);
    if (b.error) throw ApiError(400, "Failed to deserialize query string: " + *b.error);
    if (profile_ != Profile::Business) {
        throw ApiError(404, "acknowledgement is off in the home profile");
    }
    std::vector<Source> sources = db_.sources();
    for (const Source& s : sources) {
        if (s.id == b.text(0)) return html(ack_page(s, language(b.values.at(1), req)));
    }
    throw ApiError(404, "unknown source " + b.text(0));
}

}
