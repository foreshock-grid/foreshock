#include <curl/curl.h>

#include <CLI/CLI.hpp>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>

#include "frequency.hpp"

namespace {

constexpr const char* API = "https://api.energy-charts.info/frequency";
constexpr std::size_t MAX_BODY = 256UL * 1024UL * 1024UL;

struct CurlFree {
    void operator()(CURL* c) const { curl_easy_cleanup(c); }
};
struct CurlStringFree {
    void operator()(char* s) const { curl_free(s); }
};
using Curl = std::unique_ptr<CURL, CurlFree>;
using CurlString = std::unique_ptr<char, CurlStringFree>;

struct CurlGlobal {
    CurlGlobal() {
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
            throw std::runtime_error("curl init failed");
        }
    }
    ~CurlGlobal() { curl_global_cleanup(); }
    CurlGlobal(const CurlGlobal&) = delete;
    CurlGlobal& operator=(const CurlGlobal&) = delete;
};

struct Args {
    std::string region = "DE-Freiburg";
    std::string start = "2025-04-28T10:00Z";
    std::string end = "2025-04-28T10:40Z";
    std::string out = "data/raw/energy-charts";
};

std::size_t on_body(char* chunk, std::size_t size, std::size_t count, void* user) {
    auto* body = static_cast<std::string*>(user);
    std::size_t n = size * count;
    if (n > MAX_BODY - body->size()) return 0;
    body->append(chunk, n);
    return n;
}

std::string escape(CURL* curl, const std::string& s) {
    CurlString e(curl_easy_escape(curl, s.c_str(), static_cast<int>(s.size())));
    if (!e) throw std::runtime_error("curl escape failed");
    return e.get();
}

std::string fetch_body(const Args& a) {
    Curl curl(curl_easy_init());
    if (!curl) throw std::runtime_error("curl init failed");
    std::string url = std::string(API) + "?region=" + escape(curl.get(), a.region) +
                      "&start=" + escape(curl.get(), a.start) + "&end=" + escape(curl.get(), a.end);
    std::string body;
    curl_easy_setopt(curl.get(), CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, 120L);
    curl_easy_setopt(curl.get(), CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl.get(), CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, on_body);
    curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &body);
    CURLcode rc = curl_easy_perform(curl.get());
    if (rc != CURLE_OK) {
        throw std::runtime_error(std::string("request to Energy-Charts failed: ") +
                                 curl_easy_strerror(rc));
    }
    if (body.empty()) throw std::runtime_error("empty response");
    return body;
}

void write_file(const std::filesystem::path& path, const std::string& data) {
    std::ofstream f(path, std::ios::binary);
    f.write(data.data(), static_cast<std::streamsize>(data.size()));
    f.close();
    if (!f) throw std::runtime_error("cannot write " + path.string());
}

int run(const Args& a) {
    std::string body;
    {
        CurlGlobal curl;
        body = fetch_body(a);
    }
    auto freq = fetch::parse_frequency(body);
    if (!freq) throw std::runtime_error("unexpected response format");
    std::string stem = "freq_" + a.region + "_" + a.start + "_" + a.end;
    std::erase(stem, ':');
    std::filesystem::path dir(a.out);
    std::filesystem::create_directories(dir);
    std::filesystem::path csv_path = dir / (stem + ".csv");
    write_file(dir / (stem + ".json"), body);
    write_file(csv_path, fetch::to_csv(*freq));
    std::printf("%zu samples, step %s s -> %s\n", freq->unix_seconds.size(),
                fetch::step_text(*freq).c_str(), csv_path.c_str());
    std::printf("source: %s?region=%s&start=%s&end=%s\n", API, a.region.c_str(), a.start.c_str(),
                a.end.c_str());
    return 0;
}

int cli(int argc, char** argv) {
    CLI::App app{"Downloads grid frequency from the Energy-Charts API (Fraunhofer ISE, CC BY 4.0)"};
    Args a;
    app.add_option("--region", a.region, "Energy-Charts region")->capture_default_str();
    app.add_option("--start", a.start, "start time, ISO 8601")->capture_default_str();
    app.add_option("--end", a.end, "end time, ISO 8601")->capture_default_str();
    app.add_option("--out", a.out, "output directory")->capture_default_str();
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
        std::fprintf(stderr, "Error: unknown\n");
    }
    return 1;
}
