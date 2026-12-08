#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "config/yaml_loader.hpp"

namespace gateway::config {

namespace {

std::string write_temp_config(const std::string &yaml) {
    const std::string test_name = ::testing::UnitTest::GetInstance()->current_test_info()->name();
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / ("gateway_" + test_name + ".yaml");

    std::ofstream(path) << yaml;

    return path.string();
}

std::string load_error(const std::string &yaml) {
    try {
        load_config_file(write_temp_config(yaml));
    } catch (const ConfigError &e) {
        return e.what();
    }
    return "";
}

TEST(YamlLoaderTest, LoadsRoutes) {
    const core::Config config = load_config_file(write_temp_config(R"(
server:
  listen: 127.0.0.1:8080
routes:
  - name: users
    match:
      prefix: /api/users
      methods: [GET, POST]
    strip_prefix: /api
    upstreams:
      - http://users-service:9000
)"));
    EXPECT_EQ(config.server.listen.host, "127.0.0.1");
    EXPECT_EQ(config.server.listen.port, 8080);

    ASSERT_EQ(config.routes.size(), 1);
    const core::Route &route = config.routes[0];
    EXPECT_EQ(route.name, "users");
    EXPECT_EQ(route.prefix, "/api/users");
    EXPECT_EQ(route.methods, (std::vector<std::string>{"GET", "POST"}));
    EXPECT_EQ(route.strip_prefix, "/api");
    ASSERT_EQ(route.upstreams.size(), 1);
    EXPECT_EQ(route.upstreams[0].host, "users-service");
    EXPECT_EQ(route.upstreams[0].port, 9000);
}

TEST(YamlLoaderTest, UsesServerDefaults) {
    const core::Config config = load_config_file(write_temp_config(R"(
routes:
  - name: users
    match: {prefix: /api/users}
    upstreams: [http://users-service:9000]
)"));

    EXPECT_EQ(config.server.listen.host, "0.0.0.0");
    EXPECT_EQ(config.server.listen.port, 8000);
    EXPECT_TRUE(config.routes[0].methods.empty());
}

TEST(YamlLoaderTest, ReportsUnknownKeyWithLine) {
    const std::string error = load_error(R"(
routes:
  - name: users
    match: {prefix: /api/users}
    strip_prefx: /api
    upstreams: [http://users-service:9000]
)");

    EXPECT_NE(error.find("line 5"), std::string::npos) << error;
    EXPECT_NE(error.find("routes[0].strip_prefx: unknown key"), std::string::npos) << error;
}

TEST(YamlLoaderTest, ReportsMissingRequiredKey) {
    const std::string error = load_error(R"(
routes:
  - name: users
    upstreams: [http://users-service:9000]
)");

    EXPECT_NE(error.find("routes[0].match: required key is missing"), std::string::npos) << error;
}

TEST(YamlLoaderTest, ReportsBadUpstreamUrl) {
    const std::string error = load_error(R"(
routes:
  - name: users
    match: {prefix: /api/users}
    upstreams: [users-service]
)");

    EXPECT_NE(error.find("routes[0].upstreams[0]: expected http://host:port"), std::string::npos)
        << error;
}

TEST(YamlLoaderTest, ReportsYamlSyntaxError) { EXPECT_FALSE(load_error("routes: [").empty()); }

TEST(YamlLoaderTest, ReportsMissingFile) {
    EXPECT_THROW(load_config_file("/nonexistent/gateway.yaml"), ConfigError);
}

TEST(YamlLoaderTest, LoadsServerLimits) {
    const core::Config config = load_config_file(write_temp_config(R"(
server:
  max_connections: 100
  max_body_bytes: 1024
  header_read_timeout_ms: 2500
routes:
  - name: users
    match: {prefix: /api/users}
    upstreams: [http://users-service:9000]
)"));

    EXPECT_EQ(config.server.max_connections, 100);
    EXPECT_EQ(config.server.max_body_bytes, 1024);
    EXPECT_EQ(config.server.header_read_timeout, std::chrono::milliseconds(2500));
    EXPECT_EQ(config.server.max_header_bytes, core::ServerConfig{}.max_header_bytes);
}

TEST(YamlLoaderTest, LoadsRouteTimeouts) {
    const core::Config config = load_config_file(write_temp_config(R"(
routes:
  - name: users
    match: {prefix: /api/users}
    upstreams: [http://users-service:9000]
    timeout_ms: 3000
    connect_timeout_ms: 500
  - name: orders
    match: {prefix: /api/orders}
    upstreams: [http://orders-service:9000]
)"));

    EXPECT_EQ(config.routes[0].timeouts.response, std::chrono::milliseconds(3000));
    EXPECT_EQ(config.routes[0].timeouts.connect, std::chrono::milliseconds(500));

    // keys are optional: the second route gets the defaults
    EXPECT_EQ(config.routes[1].timeouts.response, core::UpstreamTimeouts{}.response);
    EXPECT_EQ(config.routes[1].timeouts.connect, core::UpstreamTimeouts{}.connect);
}

TEST(YamlLoaderTest, ReportsNegativeNumber) {
    const std::string error = load_error(R"(
server:
  max_connections: -1
routes:
  - name: users
    match: {prefix: /api/users}
    upstreams: [http://users-service:9000]
)");

    EXPECT_NE(
        error.find("server.max_connections: expected a non-negative integer"),
        std::string::npos
    ) << error;
}

TEST(YamlLoaderTest, LoadsRateLimits) {
    const core::Config config = load_config_file(write_temp_config(R"(
rate_limiting:
  algorithm: token_bucket
  api_key_header: X-Partner-Key
routes:
  - name: users
    match: {prefix: /api/users}
    upstreams: [http://users-service:9000]
    rate_limits:
      - key: client_ip
        rate: 0.5
        burst: 3
      - key: api_key
        rate: 10
        burst: 20
      - key: global
        rate: 100
        burst: 200
)"));

    EXPECT_EQ(config.rate_limiting.api_key_header, "X-Partner-Key");

    const std::vector<core::RateLimit> &limits = config.routes[0].rate_limits;
    ASSERT_EQ(limits.size(), 3);
    EXPECT_EQ(limits[0].key, core::RateLimitKey::ClientIp);
    EXPECT_DOUBLE_EQ(limits[0].params.rate, 0.5);
    EXPECT_EQ(limits[0].params.burst, 3);
    EXPECT_EQ(limits[1].key, core::RateLimitKey::ApiKey);
    EXPECT_EQ(limits[2].key, core::RateLimitKey::Global);
}

TEST(YamlLoaderTest, RateLimitsAreOptional) {
    const core::Config config = load_config_file(write_temp_config(R"(
routes:
  - name: users
    match: {prefix: /api/users}
    upstreams: [http://users-service:9000]
)"));

    EXPECT_TRUE(config.routes[0].rate_limits.empty());
    EXPECT_EQ(config.rate_limiting.api_key_header, "X-API-Key");
}

TEST(YamlLoaderTest, ReportsRateLimitWithoutKey) {
    const std::string error = load_error(R"(
routes:
  - name: users
    match: {prefix: /api/users}
    upstreams: [http://users-service:9000]
    rate_limits:
      - rate: 10
        burst: 20
)");

    EXPECT_NE(
        error.find("routes[0].rate_limits[0].key: required key is missing"),
        std::string::npos
    ) << error;
}

TEST(YamlLoaderTest, ReportsUnknownRateLimitKey) {
    const std::string error = load_error(R"(
routes:
  - name: users
    match: {prefix: /api/users}
    upstreams: [http://users-service:9000]
    rate_limits:
      - key: ip
        rate: 10
        burst: 20
)");

    EXPECT_NE(error.find("expected client_ip, api_key or global, got \"ip\""), std::string::npos)
        << error;
}

TEST(YamlLoaderTest, LoadsLoadBalancing) {
    const core::Config config = load_config_file(write_temp_config(R"(
load_balancing:
  algorithm: round_robin
routes:
  - name: users
    match: {prefix: /api/users}
    upstreams:
      - http://users-1:9000
      - http://users-2:9000
)"));

    EXPECT_EQ(config.load_balancing.algorithm, "round_robin");
    ASSERT_EQ(config.routes[0].upstreams.size(), 2);
    EXPECT_EQ(config.routes[0].upstreams[1].host, "users-2");
}

TEST(YamlLoaderTest, LoadsUpstreamPool) {
    const core::Config config = load_config_file(write_temp_config(R"(
upstream_pool:
  idle_timeout_ms: 0
routes:
  - name: users
    match: {prefix: /api/users}
    upstreams: [http://users-service:9000]
)"));

    EXPECT_EQ(config.upstream_pool.idle_timeout, std::chrono::milliseconds(0));
}

TEST(YamlLoaderTest, LoadsMonitoringListen) {
    const core::Config config = load_config_file(write_temp_config(R"(
monitoring:
  listen: 127.0.0.1:9191
routes:
  - name: users
    match: {prefix: /api/users}
    upstreams: [http://users-service:9000]
)"));

    EXPECT_EQ(config.monitoring.listen.host, "127.0.0.1");
    EXPECT_EQ(config.monitoring.listen.port, 9191);
}

} // namespace

} // namespace gateway::config