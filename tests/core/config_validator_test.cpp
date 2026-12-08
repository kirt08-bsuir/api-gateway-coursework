#include <gtest/gtest.h>

#include <chrono>
#include <string>
#include <utility>
#include <vector>

#include "core/config_validator.hpp"

namespace gateway::core {

namespace {

Route valid_route(std::string name, std::string prefix) {
    return Route{
        .name = std::move(name),
        .prefix = std::move(prefix),
        .methods = {"GET"},
        .strip_prefix = "",
        .upstreams = {{.host = "127.0.0.1", .port = 9000}},
    };
}

bool has_error(const std::vector<std::string> &errors, const std::string &text) {
    for (const std::string &error : errors) {
        if (error.find(text) != std::string::npos) {
            return true;
        }
    }
    return false;
}

TEST(ConfigValidatorTest, ValidConfigHasNoErrors) {
    Config config{.routes = {valid_route("users", "/api/users"), valid_route("root", "/")}};
    EXPECT_TRUE(validate_config(config).empty());
}

TEST(ConfigValidatorTest, RequiresAtLeastOneRoute) {
    EXPECT_TRUE(has_error(validate_config(Config{}), "at least one route"));
}

TEST(ConfigValidatorTest, RejectsDuplicatePrefix) {
    Config config{.routes = {valid_route("a", "/api"), valid_route("b", "/api")}};

    EXPECT_TRUE(has_error(validate_config(config), "duplicate prefix"));
}

TEST(ConfigValidatorTest, RejectsDuplicateName) {
    Config config{.routes = {valid_route("a", "/one"), valid_route("a", "/two")}};

    EXPECT_TRUE(has_error(validate_config(config), "duplicate route name"));
}

TEST(ConfigValidatorTest, RejectsPrefixWithTrailingSlash) {
    Config config{.routes = {valid_route("a", "/api/")}};

    EXPECT_TRUE(has_error(validate_config(config), "must not end with '/'"));
}

TEST(ConfigValidatorTest, RejectsStripPrefixThatIsNotPrefix) {
    Route route = valid_route("users", "/api/users");
    route.strip_prefix = "/v2";

    EXPECT_TRUE(has_error(validate_config(Config{.routes = {route}}), "is not a prefix"));
}

TEST(ConfigValidatorTest, RejectsUnknownMethod) {
    Route route = valid_route("users", "/api/users");
    route.methods = {"get"};

    EXPECT_TRUE(has_error(validate_config(Config{.routes = {route}}), "unknown method \"get\""));
}

TEST(ConfigValidatorTest, RequiresUpstream) {
    Route route = valid_route("users", "/api/users");
    route.upstreams.clear();

    EXPECT_TRUE(has_error(validate_config(Config{.routes = {route}}), "at least one upstream"));
}

TEST(ConfigValidatorTest, CollectsAllErrors) {
    Route route = valid_route("", "api");
    route.methods = {"FETCH"};

    EXPECT_EQ(validate_config(Config{.routes = {route}}).size(), 3);
}

TEST(ConfigValidatorTest, RejectsZeroServerLimits) {
    Config config{.routes = {valid_route("users", "/api/users")}};
    config.server.max_connections = 0;
    config.server.header_read_timeout = std::chrono::milliseconds::zero();

    const std::vector<std::string> errors = validate_config(config);

    EXPECT_TRUE(has_error(errors, "server.max_connections: must be greater than 0"));
    EXPECT_TRUE(has_error(errors, "server.header_read_timeout_ms: must be greater than 0"));
}

TEST(ConfigValidatorTest, RejectsTooSmallHeaderLimit) {
    Config config{.routes = {valid_route("users", "/api/users")}};
    config.server.max_header_bytes = 100;

    EXPECT_TRUE(has_error(validate_config(config), "server.max_header_bytes"));
}

TEST(ConfigValidatorTest, RejectsZeroRouteTimeouts) {
    Route route = valid_route("users", "/api/users");
    route.timeouts.connect = std::chrono::milliseconds::zero();
    route.timeouts.response = std::chrono::milliseconds::zero();

    const std::vector<std::string> errors = validate_config(Config{.routes = {route}});

    EXPECT_TRUE(has_error(errors, "routes[0] (users): connect_timeout_ms must be greater than 0"));
    EXPECT_TRUE(has_error(errors, "routes[0] (users): timeout_ms must be greater than 0"));
}

TEST(ConfigValidatorTest, RejectsBadRateLimits) {
    Route route = valid_route("users", "/api/users");
    route.rate_limits = {
        {.key = RateLimitKey::ClientIp, .params = {.rate = 0.0, .burst = 10}},
        {.key = RateLimitKey::Global, .params = {.rate = 10.0, .burst = 0}},
    };

    const std::vector<std::string> errors = validate_config(Config{.routes = {route}});

    EXPECT_EQ(errors.size(), 2);
    EXPECT_TRUE(has_error(errors, "routes[0] (users): rate_limits[0].rate must be between"));
    EXPECT_TRUE(has_error(errors, "routes[0] (users): rate_limits[1].burst must be greater than 0")
    );
}

TEST(ConfigValidatorTest, RejectsEmptyApiKeyHeader) {
    Config config{.routes = {valid_route("users", "/api/users")}};
    config.rate_limiting.api_key_header = "";

    EXPECT_TRUE(has_error(validate_config(config), "rate_limiting.api_key_header"));
}

TEST(ConfigValidatorTest, RejectsUnknownRateLimitAlgorithm) {
    Config config{.routes = {valid_route("users", "/api/users")}};
    config.rate_limiting.algorithm = "magic";

    EXPECT_TRUE(has_error(validate_config(config), "unknown algorithm \"magic\""));
}

TEST(ConfigValidatorTest, RejectsUnknownLoadBalancer) {
    Config config{.routes = {valid_route("users", "/api/users")}};
    config.load_balancing.algorithm = "magic";

    EXPECT_TRUE(has_error(validate_config(config), "load_balancing.algorithm: unknown algorithm"));
}

TEST(ConfigValidatorTest, AllowsSeveralUpstreams) {
    Route route = valid_route("users", "/api/users");
    route.upstreams.push_back({.host = "127.0.0.1", .port = 9001});

    EXPECT_TRUE(validate_config(Config{.routes = {route}}).empty());
}

TEST(ConfigValidatorTest, RejectsQuotesInRouteName) {
    const Config config{.routes = {valid_route("us\"ers", "/api/users")}};

    EXPECT_TRUE(has_error(validate_config(config), "name may contain only"));
}

} // namespace

} // namespace gateway::core