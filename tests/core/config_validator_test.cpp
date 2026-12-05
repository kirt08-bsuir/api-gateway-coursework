#include <gtest/gtest.h>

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

} // namespace

} // namespace gateway::core