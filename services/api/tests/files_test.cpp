#include "files.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

namespace {

using namespace api;
namespace fs = std::filesystem;

TEST(Files, DatesRoundTrip) {
    EXPECT_EQ(http_date(784111777), "Sun, 06 Nov 1994 08:49:37 GMT");
    EXPECT_EQ(parse_http_date("Sun, 06 Nov 1994 08:49:37 GMT"), 784111777);
    EXPECT_EQ(parse_http_date("Sun Nov  6 08:49:37 1994"), 784111777);
    EXPECT_FALSE(parse_http_date("yesterday").has_value());
}

TEST(Files, MimeFollowsTheExtension) {
    EXPECT_EQ(mime_for("index.html"), "text/html");
    EXPECT_EQ(mime_for("app.JS"), "text/javascript");
    EXPECT_EQ(mime_for("x.svg"), "image/svg+xml");
    EXPECT_EQ(mime_for("noext"), "application/octet-stream");
    EXPECT_EQ(mime_for(".hidden"), "application/octet-stream");
}

TEST(Files, PathsNeverLeaveTheDirectory) {
    fs::path base = "/srv/dist";
    EXPECT_EQ(dir_path(base, "/a/b.js"), fs::path("/srv/dist/a/b.js"));
    EXPECT_EQ(dir_path(base, "//a/./b"), fs::path("/srv/dist/a/b"));
    EXPECT_EQ(dir_path(base, "/"), base);
    EXPECT_FALSE(dir_path(base, "/../etc/passwd").has_value());
    EXPECT_FALSE(dir_path(base, "/a/%2e%2e/b").has_value());
    EXPECT_FALSE(dir_path(base, "/%ff").has_value());
}

TEST(Files, RangesFollowTheRfc) {
    bool multiple = false;
    auto r = parse_range("bytes=0-9", 100, multiple);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r.value_or(RangeSpec{999, 999}).start, 0U);
    EXPECT_EQ(r.value_or(RangeSpec{999, 999}).end, 9U);
    r = parse_range("bytes=-10", 100, multiple);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r.value_or(RangeSpec{999, 999}).start, 90U);
    EXPECT_EQ(r.value_or(RangeSpec{999, 999}).end, 99U);
    r = parse_range("bytes=95-", 100, multiple);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r.value_or(RangeSpec{999, 999}).end, 99U);
    EXPECT_FALSE(parse_range("bytes=200-", 100, multiple).has_value());
    EXPECT_FALSE(parse_range("bytes=5-1", 100, multiple).has_value());
    EXPECT_FALSE(parse_range("items=0-1", 100, multiple).has_value());
    EXPECT_FALSE(parse_range("bytes=0-1,5-6", 100, multiple).has_value());
    EXPECT_TRUE(multiple);
    EXPECT_FALSE(parse_range("bytes=0-5,3-9", 100, multiple).has_value());
    EXPECT_FALSE(multiple);
}

TEST(Files, ServesFilesAndFallsBackToIndex) {
    fs::path dir = fs::temp_directory_path() / "foreshock-api-files-test";
    fs::create_directories(dir / "assets");
    std::ofstream(dir / "index.html") << "<html>";
    std::ofstream(dir / "assets" / "a.js") << "let a;";
    HttpRequest req;
    req.method = "GET";
    req.target = "/assets/a.js";
    HttpResponse r = serve_dir(dir, req);
    EXPECT_EQ(r.status, 200);
    EXPECT_EQ(r.body, "let a;");
    EXPECT_EQ(r.content_type, "text/javascript");
    req.target = "/nope";
    r = serve_dir(dir, req);
    EXPECT_EQ(r.status, 404);
    EXPECT_EQ(r.body, "<html>");
    req.target = "/../../etc/passwd";
    r = serve_dir(dir, req);
    EXPECT_EQ(r.status, 404);
    EXPECT_EQ(r.body, "<html>");
    req.target = "/assets?x=1";
    r = serve_dir(dir, req);
    EXPECT_EQ(r.status, 307);
    EXPECT_EQ(r.headers.front().second, "/assets/?x=1");
    req.target = "/a%00b";
    EXPECT_EQ(serve_dir(dir, req).status, 404);
    req.method = "HEAD";
    EXPECT_EQ(serve_dir(dir, req).status, 500);
    req.method = "POST";
    EXPECT_EQ(serve_dir(dir, req).status, 405);
    fs::remove_all(dir);
}

}
