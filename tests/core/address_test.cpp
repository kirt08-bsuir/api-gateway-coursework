#include <gtest/gtest.h>

#include "core/address.hpp"

namespace gateway::core {

namespace {

TEST(ParseHostPortTest, ParsesHostAndPort) {
    const auto result = parse_host_port("0.0.0.0:8000");

    ASSERT_TRUE(result.has_value()); // if this check fails, the test fails and don't go forward
    EXPECT_EQ(result->host, "0.0.0.0");
    EXPECT_EQ(result->port, 8000);
}

TEST(ParseHostPortTest, RejectsMissingPort) {
    EXPECT_FALSE(parse_host_port("localhost").has_value());
    EXPECT_FALSE(parse_host_port("localhost:").has_value());
    EXPECT_FALSE(parse_host_port(":8000").has_value());
}

TEST(ParseHostPortTest, RejectsBadPort) {
    EXPECT_FALSE(parse_host_port("host:0").has_value());
    EXPECT_FALSE(parse_host_port("host:65536").has_value());
    EXPECT_FALSE(parse_host_port("host:80x").has_value());
    EXPECT_FALSE(parse_host_port("host:-1").has_value());
}

TEST(ParseUpstreamUrlTest, ParsesHttpUrl) {
    const auto result = parse_upstream_url("http://users-service:9000");

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->host, "users-service");
    EXPECT_EQ(result->port, 9000);
}

TEST(ParseUpstreamUrlTest, AcceptsTrailingSlash) {
    EXPECT_TRUE(parse_upstream_url("http://users-service:9000/").has_value());
}

TEST(ParseUpstreamUrlTest, RejectsOtherSchemes) {
    EXPECT_FALSE(parse_upstream_url("https://users-service:9000").has_value());
    EXPECT_FALSE(parse_upstream_url("users-service:9000").has_value());
}

TEST(ParseUpstreamUrlTest, RejectsPath) {
    EXPECT_FALSE(parse_upstream_url("http://users-service:9000/api").has_value());
}

} // namespace

} // namespace gateway::core