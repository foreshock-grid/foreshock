#include <httplib.h>

#include <CLI/CLI.hpp>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>

#include "db.hpp"
#include "files.hpp"
#include "notify.hpp"
#include "routes.hpp"
#include "status.hpp"
#include "text.hpp"

namespace {

using namespace api;

volatile std::sig_atomic_t stop_requested = 0;

void on_signal(int) { stop_requested = 1; }

constexpr std::size_t BODY_LIMIT = static_cast<std::size_t>(2) * 1024 * 1024;

struct Args {
    std::string listen = "127.0.0.1:8080";
    std::optional<std::string> dashboard;
    std::string db = "host=localhost user=foreshock password=foreshock-dev dbname=foreshock";
    std::string profile = "business";
    std::optional<std::string> ntfy_url;
    std::optional<std::string> ntfy_token;
    std::optional<std::string> notify;
    std::string notify_lang = "en";
};

std::optional<std::string> header(const httplib::Request& req, const char* name) {
    auto it = req.headers.find(name);
    if (it == req.headers.end()) return std::nullopt;
    return it->second;
}

HttpRequest convert(const httplib::Request& req) {
    HttpRequest r;
    r.method = req.method;
    r.target = req.target;
    r.accept_language = header(req, "Accept-Language");
    r.sec_fetch_site = header(req, "Sec-Fetch-Site");
    r.content_type = header(req, "Content-Type");
    r.range = header(req, "Range");
    r.if_modified_since = header(req, "If-Modified-Since");
    r.if_unmodified_since = header(req, "If-Unmodified-Since");
    return r;
}

void send(const HttpResponse& r, httplib::Response& res) {
    res.status = r.status;
    for (const auto& [name, value] : r.headers) res.set_header(name, value);
    if (r.content_type) res.set_header("Content-Type", *r.content_type);
    res.set_header("Date", http_date(std::chrono::duration_cast<std::chrono::seconds>(
                                         std::chrono::system_clock::now().time_since_epoch())
                                         .count()));
    res.body = r.body;
}

std::optional<std::pair<std::string, int>> split_listen(const std::string& listen) {
    std::size_t colon = listen.rfind(':');
    if (colon == std::string::npos || colon == 0) return std::nullopt;
    std::string host = listen.substr(0, colon);
    if (host.size() >= 2 && host.front() == '[' && host.back() == ']') {
        host = host.substr(1, host.size() - 2);
    }
    std::string port_text = listen.substr(colon + 1);
    if (port_text.empty() || port_text.size() > 5) return std::nullopt;
    int port = 0;
    for (char c : port_text) {
        if (c < '0' || c > '9') return std::nullopt;
        port = port * 10 + (c - '0');
    }
    if (port > 65535) return std::nullopt;
    return std::make_pair(host, port);
}

void watch(Db& db, Profile profile, const Ntfy& ntfy, const std::set<Topic>& topics, Lang lang,
           const std::atomic<bool>& stop) {
    Watcher w;
    while (!stop) {
        try {
            std::vector<Source> sources = db.sources();
            std::vector<Latest> latest = db.latest();
            std::vector<Card> cs = cards(sources, latest, now_us());
            fill(db, profile, latest, cs);
            for (const Notice& n : w.step(cs, lang, topics)) {
                try {
                    ntfy.send(n);
                } catch (const std::exception& e) {
                    std::fprintf(stderr, "api: notification not sent: %s\n", e.what());
                }
            }
        } catch (const std::exception& e) {
            std::fprintf(stderr, "api: notifications: %s\n", e.what());
        }
        for (int i = 0; i < 100 && !stop; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
}

void install(httplib::Server& svr, Api& api) {
    auto plain = [&api](const httplib::Request& req, httplib::Response& res) {
        send(api.handle(convert(req)), res);
    };
    constexpr const char* any = R"([\s\S]*)";
    svr.Get(any, plain);
    svr.Put(any, plain);
    svr.Patch(any, plain);
    svr.Delete(any, plain);
    svr.Options(any, plain);
    svr.Post(any, [&api](const httplib::Request& req, httplib::Response& res,
                         const httplib::ContentReader& reader) {
        HttpRequest r = convert(req);
        bool multipart = r.content_type && r.content_type->starts_with("multipart/form-data");
        bool close = multipart;
        if (!multipart) {
            std::string body;
            bool ok = reader([&body](const char* data, std::size_t n) {
                if (body.size() + n > BODY_LIMIT) return false;
                body.append(data, n);
                return true;
            });
            if (ok) {
                r.body = std::move(body);
            } else {
                r.body_too_large = true;
                close = true;
            }
        }
        send(api.handle(r), res);
        if (close) res.set_header("Connection", "close");
    });
    svr.set_pre_routing_handler([](const httplib::Request& req, httplib::Response&) {
        auto& mutable_req = const_cast<httplib::Request&>(req);
        mutable_req.headers.erase("Accept-Encoding");
        mutable_req.ranges.clear();
        return httplib::Server::HandlerResponse::Unhandled;
    });
    svr.set_payload_max_length(BODY_LIMIT);
    svr.set_keep_alive_max_count(1000);
    svr.set_exception_handler(
        [](const httplib::Request&, httplib::Response& res, const std::exception_ptr&) {
            res.status = 500;
            res.set_content("database error", "text/plain; charset=utf-8");
        });
}

int run(const Args& a) {
    std::optional<Profile> profile = parse_profile(a.profile);
    std::optional<Lang> lang = parse_lang(a.notify_lang);
    if (!profile || !lang) throw std::runtime_error("invalid option");
    auto db = std::make_unique<Db>(a.db);
    std::optional<Ntfy> ntfy;
    std::set<Topic> topics;
    if (a.ntfy_url) {
        ntfy = Ntfy::create(*a.ntfy_url, a.ntfy_token);
        topics = a.notify ? parse_topics(*a.notify) : defaults(*profile);
        std::fputs("api: notifications on\n", stderr);
    }
    std::optional<std::filesystem::path> dashboard;
    if (a.dashboard) dashboard = std::filesystem::path(*a.dashboard);
    Api api(*db, *profile, dashboard);
    httplib::Server svr;
    install(svr, api);
    auto where = split_listen(a.listen);
    bool bound = false;
    if (where) {
        bound = where->second == 0 ? svr.bind_to_any_port(where->first) > 0
                                   : svr.bind_to_port(where->first, where->second);
    }
    if (!bound) throw std::runtime_error("cannot listen on " + a.listen);
    std::fprintf(stderr, "api: http://%s\n", a.listen.c_str());
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
    std::atomic<bool> stop{false};
    std::atomic<bool> done{false};
    std::thread watcher;
    if (ntfy) {
        watcher = std::thread([&] { watch(*db, *profile, *ntfy, topics, *lang, stop); });
    }
    std::thread stopper([&] {
        while (!done) {
            if (stop_requested != 0) {
                stop = true;
                svr.stop();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    });
    bool listened = svr.listen_after_bind();
    done = true;
    stop = true;
    stopper.join();
    if (watcher.joinable()) watcher.join();
    if (!listened && stop_requested == 0) throw std::runtime_error("server stopped unexpectedly");
    return 0;
}

int cli(int argc, char** argv) {
    CLI::App app{"Serves sources, samples, scores and events to the dashboard"};
    Args a;
    app.add_option("--listen", a.listen)->envname("FORESHOCK_API_LISTEN")->capture_default_str();
    app.add_option("--dashboard", a.dashboard,
                   "built dashboard to serve at /, e.g. apps/dashboard/dist");
    app.add_option("--db", a.db)->envname("FORESHOCK_DB");
    app.add_option("--profile", a.profile,
                   "status page for a home (plain) or a business (scores and detail)")
        ->envname("FORESHOCK_PROFILE")
        ->capture_default_str()
        ->check(CLI::Validator(
            [](const std::string& s) {
                return parse_profile(s) ? std::string()
                                        : "unknown profile " + s + "; use home or business";
            },
            "home|business"));
    app.add_option("--ntfy-url", a.ntfy_url,
                   "ntfy topic to push notifications to, e.g. https://ntfy.sh/my-topic; off when "
                   "unset")
        ->envname("FORESHOCK_NTFY_URL");
    app.add_option("--ntfy-token", a.ntfy_token)->envname("FORESHOCK_NTFY_TOKEN");
    app.add_option("--notify", a.notify,
                   "comma list of instability, power, voltage, gap, silent; default from the "
                   "profile")
        ->envname("FORESHOCK_NOTIFY");
    app.add_option("--notify-lang", a.notify_lang)
        ->envname("FORESHOCK_NOTIFY_LANG")
        ->capture_default_str()
        ->check(CLI::Validator(
            [](const std::string& s) {
                return parse_lang(s) ? std::string() : "unknown language " + s + "; use en or pt";
            },
            "en|pt"));
    CLI11_PARSE(app, argc, argv);
    return run(a);
}

}

int main(int argc, char** argv) {
    try {
        return cli(argc, argv);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Error: %s\n", e.what());
    } catch (...) {
        std::fputs("Error: unexpected failure\n", stderr);
    }
    return 1;
}
