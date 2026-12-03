#include "files.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>

#include "text.hpp"

namespace api {
namespace {

enum class Outcome : std::uint8_t { Missing, Served };

struct Served {
    Outcome outcome = Outcome::Missing;
    HttpResponse response;
};

struct Meta {
    bool is_dir = false;
    std::uint64_t size = 0;
    std::int64_t mtime = 0;
};

std::optional<Meta> stat_of(const std::filesystem::path& p) {
    struct stat st {};
    if (::stat(p.c_str(), &st) != 0) return std::nullopt;
    Meta m;
    m.is_dir = S_ISDIR(st.st_mode);
    m.size = static_cast<std::uint64_t>(st.st_size);
    m.mtime = static_cast<std::int64_t>(st.st_mtime);
    return m;
}

HttpResponse empty(int status) {
    HttpResponse r;
    r.status = status;
    return r;
}

bool strict_u64(std::string_view s, std::uint64_t& out) {
    if (s.empty() || s[0] == '+' || (s.size() > 1 && s[0] == '0')) return false;
    std::uint64_t v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        std::uint64_t digit = static_cast<std::uint64_t>(c - '0');
        if (v > (UINT64_MAX - digit) / 10) return false;
        v = v * 10 + digit;
    }
    out = v;
    return true;
}

bool is_ws(char c) { return c == ' ' || c == '\t'; }

std::optional<std::string_view> trim_range(std::string_view s) {
    if (!s.empty() && is_ws(s.back())) return std::nullopt;
    std::size_t count = static_cast<std::size_t>(std::count_if(s.begin(), s.end(), is_ws));
    if (count > 1) return std::nullopt;
    if (!s.empty() && is_ws(s.front())) s.remove_prefix(1);
    return s;
}

struct Raw {
    bool from_last = false;
    bool to_end = false;
    std::uint64_t first = 0;
    std::uint64_t last = 0;
};

std::optional<Raw> parse_one(std::string_view range) {
    std::size_t dash = range.find('-');
    if (dash == std::string_view::npos) return std::nullopt;
    std::string_view start = range.substr(0, dash);
    std::string_view end = range.substr(dash + 1);
    Raw r;
    if (start.empty()) {
        std::uint64_t n = 0;
        if (!strict_u64(end, n) || n == 0) return std::nullopt;
        r.from_last = true;
        r.to_end = true;
        r.first = n;
        return r;
    }
    if (!strict_u64(start, r.first)) return std::nullopt;
    if (end.empty()) {
        r.to_end = true;
        return r;
    }
    if (!strict_u64(end, r.last)) return std::nullopt;
    return r;
}

std::string content_type_for(const std::filesystem::path& p) {
    return mime_for(p.filename().string());
}

std::optional<std::string> read_file(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return std::nullopt;
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) return std::nullopt;
    return data;
}

Served serve_file(const std::filesystem::path& path, const HttpRequest& req) {
    Served out;
    auto meta = stat_of(path);
    if (!meta || meta->is_dir) return out;
    std::optional<std::string> data;
    if (req.method != "HEAD") {
        data = read_file(path);
        if (!data) return out;
    }
    out.outcome = Outcome::Served;
    std::optional<std::int64_t> since_unmodified;
    if (req.if_unmodified_since) since_unmodified = parse_http_date(*req.if_unmodified_since);
    std::optional<std::int64_t> since_modified;
    if (req.if_modified_since) since_modified = parse_http_date(*req.if_modified_since);
    if (since_unmodified && !(*since_unmodified >= meta->mtime)) {
        out.response = empty(412);
        return out;
    }
    if (since_modified && !(*since_modified < meta->mtime)) {
        out.response = empty(304);
        return out;
    }
    HttpResponse& r = out.response;
    r.content_type = content_type_for(path);
    r.headers.emplace_back("accept-ranges", "bytes");
    r.headers.emplace_back("last-modified", http_date(meta->mtime));
    std::string body = data ? std::move(*data) : std::string(meta->size, ' ');
    if (!req.range) {
        r.body = std::move(body);
        return out;
    }
    bool multiple = false;
    auto range = parse_range(*req.range, meta->size, multiple);
    if (multiple) {
        r.status = 416;
        r.headers.emplace_back("content-range", "bytes */" + std::to_string(meta->size));
        r.body = "Cannot serve multipart range requests";
    } else if (!range) {
        r.status = 416;
        r.headers.emplace_back("content-range", "bytes */" + std::to_string(meta->size));
    } else {
        r.status = 206;
        r.headers.emplace_back("content-range", "bytes " + std::to_string(range->start) + "-" +
                                                    std::to_string(range->end) + "/" +
                                                    std::to_string(meta->size));
        if (meta->size > 0) {
            r.body = body.substr(static_cast<std::size_t>(range->start),
                                 static_cast<std::size_t>(range->end - range->start + 1));
        }
    }
    return out;
}

HttpResponse fallback(const std::filesystem::path& dir, const HttpRequest& req) {
    Served s = serve_file(dir / "index.html", req);
    if (s.outcome == Outcome::Missing) return empty(404);
    s.response.status = 404;
    return std::move(s.response);
}

std::string path_only(std::string_view target) {
    return std::string(target.substr(0, target.find('?')));
}

std::string query_only(std::string_view target) {
    std::size_t q = target.find('?');
    return q == std::string_view::npos ? std::string() : std::string(target.substr(q + 1));
}

}

std::string http_date(std::int64_t unix_seconds) {
    std::time_t t = static_cast<std::time_t>(unix_seconds);
    std::tm tm{};
    gmtime_r(&t, &tm);
    std::array<char, 64> buffer{};
    std::size_t n = std::strftime(buffer.data(), buffer.size(), "%a, %d %b %Y %H:%M:%S GMT", &tm);
    return std::string(buffer.data(), n);
}

std::optional<std::int64_t> parse_http_date(std::string_view s) {
    for (char c : s) {
        if (c == '\0') return std::nullopt;
    }
    std::string text(s);
    constexpr std::array<const char*, 3> formats{
        "%a, %d %b %Y %H:%M:%S GMT", "%A, %d-%b-%y %H:%M:%S GMT", "%a %b %e %H:%M:%S %Y"};
    for (const char* format : formats) {
        std::tm tm{};
        const char* end = strptime(text.c_str(), format, &tm);
        if (end != nullptr && *end == '\0') {
            return static_cast<std::int64_t>(timegm(&tm));
        }
    }
    return std::nullopt;
}

std::string mime_for(std::string_view file_name) {
    static const std::map<std::string, std::string, std::less<>> table{
        {"atom", "application/atom+xml"},
        {"avif", "image/avif"},
        {"bin", "application/octet-stream"},
        {"bmp", "image/bmp"},
        {"css", "text/css"},
        {"csv", "text/csv"},
        {"eot", "application/vnd.ms-fontobject"},
        {"gif", "image/gif"},
        {"gz", "application/gzip"},
        {"htm", "text/html"},
        {"html", "text/html"},
        {"ico", "image/x-icon"},
        {"ics", "text/calendar"},
        {"jpeg", "image/jpeg"},
        {"jpg", "image/jpeg"},
        {"js", "text/javascript"},
        {"json", "application/json"},
        {"jsonld", "application/ld+json"},
        {"jsx", "text/javascript"},
        {"map", "text/plain"},
        {"md", "text/markdown"},
        {"mjs", "application/javascript"},
        {"mp3", "audio/mpeg"},
        {"mp4", "video/mp4"},
        {"ogg", "audio/ogg"},
        {"otf", "application/font-sfnt"},
        {"pdf", "application/pdf"},
        {"png", "image/png"},
        {"rss", "application/rss+xml"},
        {"svg", "image/svg+xml"},
        {"tif", "image/tiff"},
        {"tiff", "image/tiff"},
        {"ts", "video/vnd.dlna.mpeg-tts"},
        {"ttf", "font/ttf"},
        {"txt", "text/plain"},
        {"wasm", "application/wasm"},
        {"webm", "video/webm"},
        {"webmanifest", "application/manifest+json"},
        {"webp", "image/webp"},
        {"woff", "application/font-woff"},
        {"woff2", "font/woff2"},
        {"xhtml", "application/xhtml+xml"},
        {"xml", "text/xml"},
        {"zip", "application/zip"},
    };
    std::size_t dot = file_name.rfind('.');
    if (dot == std::string_view::npos || dot == 0) return "application/octet-stream";
    auto it = table.find(to_ascii_lower(file_name.substr(dot + 1)));
    return it == table.end() ? "application/octet-stream" : it->second;
}

std::optional<std::filesystem::path> dir_path(const std::filesystem::path& base,
                                              std::string_view raw_path) {
    while (!raw_path.empty() && raw_path.front() == '/') raw_path.remove_prefix(1);
    std::string decoded = percent_decode(raw_path, false);
    if (!valid_utf8(decoded)) return std::nullopt;
    std::filesystem::path out = base;
    std::size_t pos = 0;
    while (pos <= decoded.size()) {
        std::size_t slash = decoded.find('/', pos);
        std::string part = decoded.substr(pos, slash == std::string::npos ? slash : slash - pos);
        if (part == "..") return std::nullopt;
        if (!part.empty() && part != ".") out /= part;
        if (slash == std::string::npos) break;
        pos = slash + 1;
    }
    return out;
}

std::optional<RangeSpec> parse_range(std::string_view header, std::uint64_t size, bool& multiple) {
    multiple = false;
    std::size_t at = header.find("bytes=");
    if (at == std::string_view::npos || at != 0) return std::nullopt;
    std::string_view list = header.substr(6);
    if (!list.empty() && is_ws(list.front())) return std::nullopt;
    std::vector<Raw> parsed;
    bool failed = false;
    std::size_t pos = 0;
    while (pos <= list.size()) {
        std::size_t comma = list.find(',', pos);
        std::string_view part =
            list.substr(pos, comma == std::string_view::npos ? comma : comma - pos);
        auto trimmed = trim_range(part);
        std::optional<Raw> one;
        if (trimmed) one = parse_one(*trimmed);
        if (one) {
            parsed.push_back(*one);
        } else {
            failed = true;
        }
        if (comma == std::string_view::npos) break;
        pos = comma + 1;
    }
    if (failed || parsed.empty()) return std::nullopt;
    std::vector<RangeSpec> valid;
    for (const Raw& r : parsed) {
        std::uint64_t start = r.first;
        if (r.from_last) {
            if (r.first > size) return std::nullopt;
            start = size - r.first;
        }
        std::uint64_t last_byte = size == 0 ? 0 : size - 1;
        std::uint64_t end = r.to_end ? last_byte : std::min(r.last, last_byte);
        if (start > end) return std::nullopt;
        valid.push_back(RangeSpec{start, end});
    }
    for (std::size_t i = 0; i < valid.size(); ++i) {
        for (std::size_t j = i + 1; j < valid.size(); ++j) {
            if (valid[i].start <= valid[j].end && valid[j].start <= valid[i].end) {
                return std::nullopt;
            }
        }
    }
    if (valid.size() > 1) {
        multiple = true;
        return std::nullopt;
    }
    return valid.front();
}

HttpResponse serve_dir(const std::filesystem::path& dir, const HttpRequest& req) {
    if (req.method != "GET" && req.method != "HEAD") {
        HttpResponse r = empty(405);
        r.headers.emplace_back("allow", "GET,HEAD");
        return r;
    }
    std::string path = path_only(req.target);
    auto file = dir_path(dir, path);
    if (!file) return fallback(dir, req);
    if (file->native().find('\0') != std::string::npos) {
        return req.method == "HEAD" ? empty(500) : fallback(dir, req);
    }
    auto meta = stat_of(*file);
    if (meta && meta->is_dir) {
        if (path.ends_with('/')) {
            *file /= "index.html";
        } else {
            HttpResponse r = empty(307);
            std::string query = query_only(req.target);
            std::string location = path + "/";
            if (req.target.find('?') != std::string::npos) location += "?" + query;
            r.headers.emplace_back("location", location);
            return r;
        }
    }
    Served s = serve_file(*file, req);
    if (s.outcome == Outcome::Missing) return fallback(dir, req);
    return std::move(s.response);
}

}
