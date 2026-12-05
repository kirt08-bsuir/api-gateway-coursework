#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/headers.hpp"

namespace gateway::core {

namespace {

const Upstream upstream{.host = "127.0.0.1", .port = 9000};

bool contains(const std::vector<std::string> &names, const std::string &name) {
    return std::ranges::find(names, name) != names.end();
}

TEST(HopByHopTest, ContainsStandardHeaders) {
    const std::vector<std::string> names = hop_by_hop_headers("");

    EXPECT_TRUE(contains(names, "connection"));
    EXPECT_TRUE(contains(names, "transfer-encoding"));
    EXPECT_TRUE(contains(names, "upgrade"));
    EXPECT_FALSE(contains(names, "content-length"));
}

TEST(HopByHopTest, AddsHeadersListedInConnection) {
    const std::vector<std::string> names = hop_by_hop_headers("keep-alive, X-Custom ,Foo");

    EXPECT_TRUE(contains(names, "x-custom"));
    EXPECT_TRUE(contains(names, "foo"));
}

TEST(HopByHopTest, IgnoresEmptyTokens) {
    const std::vector<std::string> names = hop_by_hop_headers(" , ,close,");

    EXPECT_TRUE(contains(names, "close"));
    EXPECT_FALSE(contains(names, ""));
}

TEST(RequestIdTest, AcceptsUuid) {
    EXPECT_TRUE(is_valid_request_id("3f2b8c1e-9d4a-4e6b-8f0a-1c2d3e4f5a6b"));
    EXPECT_TRUE(is_valid_request_id("req_42.retry"));
}

TEST(RequestIdTest, RejectsBadIds) {
    EXPECT_FALSE(is_valid_request_id(""));
    EXPECT_FALSE(is_valid_request_id("has space"));
    EXPECT_FALSE(is_valid_request_id("quote\"inside"));
    EXPECT_FALSE(is_valid_request_id(std::string(129, 'a')));
}

TEST(RewriteLocationTest, PrependsStripPrefixToPath) {
    EXPECT_EQ(rewrite_location("/users/42", "/api", upstream), "/api/users/42");
}

TEST(RewriteLocationTest, KeepsQuery) {
    EXPECT_EQ(rewrite_location("/users?page=2", "/api", upstream), "/api/users?page=2");
}

TEST(RewriteLocationTest, ConvertsUpstreamUrlToPath) {
    EXPECT_EQ(
        rewrite_location("http://127.0.0.1:9000/fast", "/api/svc", upstream),
        "/api/svc/fast"
    );
    EXPECT_EQ(rewrite_location("http://127.0.0.1:9000", "/api/svc", upstream), "/api/svc/");
}

TEST(RewriteLocationTest, LeavesForeignUrlsAlone) {
    EXPECT_EQ(rewrite_location("https://example.com/x", "/api", upstream), "https://example.com/x");
    EXPECT_EQ(
        rewrite_location("http://127.0.0.1:90001/x", "/api", upstream),
        "http://127.0.0.1:90001/x"
    );
    EXPECT_EQ(rewrite_location("//evil.com/x", "/api", upstream), "//evil.com/x");
    EXPECT_EQ(rewrite_location("relative/path", "/api", upstream), "relative/path");
}

TEST(RewriteLocationTest, NoStripPrefixKeepsPath) {
    EXPECT_EQ(rewrite_location("/users/42", "", upstream), "/users/42");
    EXPECT_EQ(rewrite_location("http://127.0.0.1:9000/users", "", upstream), "/users");
}

} // namespace

} // namespace gateway::core