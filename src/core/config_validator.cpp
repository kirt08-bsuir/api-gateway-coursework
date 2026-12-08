#include "core/config_validator.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "core/load_balancing/algorithm_factory.hpp"
#include "core/rate_limiting/algorithm_factory.hpp"
#include "core/router.hpp"

namespace gateway::core {

namespace {

constexpr std::array<std::string_view, 7> known_methods{
    "GET",
    "HEAD",
    "POST",
    "PUT",
    "PATCH",
    "DELETE",
    "OPTIONS",
};

bool is_valid_path_prefix(std::string_view prefix) {
    return prefix.starts_with('/') && (prefix == "/" || !prefix.ends_with('/'));
}

bool is_valid_route_name(std::string_view route_name) {
    return std::ranges::all_of(route_name, [](unsigned char c) {
        return std::isalnum(c) || c == '-' || c == '_';
    });
}

constexpr std::size_t min_headers_bytes = 1024;
constexpr std::size_t max_headers_bytes = 1024 * 1024;

constexpr double min_rate = 0.0001; // ~ one request per 3 hours
constexpr double max_rate = 1'000'000.0;

void validate_server(const ServerConfig &server, std::vector<std::string> &errors) {
    const auto require = [&](bool condition, std::string_view key, std::string_view rule) {
        if (!condition) {
            errors.push_back(std::format("server.{}: {}", key, rule));
        }
    };

    require(server.threads > 0, "threads", "must be greater than 0");

    require(server.max_connections > 0, "max_connections", "must be greater than 0");
    require(
        server.max_header_bytes >= min_headers_bytes &&
            server.max_header_bytes <= max_headers_bytes,
        "max_header_bytes",
        "must be between 1024 and 1048576"
    );

    using std::chrono::milliseconds;
    require(
        server.idle_timeout > milliseconds::zero(),
        "idle_timeout_ms",
        "must be greater than 0"
    );
    require(
        server.header_read_timeout > milliseconds::zero(),
        "header_read_timeout_ms",
        "must be greater than 0"
    );
    require(
        server.body_read_timeout > milliseconds::zero(),
        "body_read_timeout_ms",
        "must be greater than 0"
    );
    require(
        server.write_timeout > milliseconds::zero(),
        "write_timeout_ms",
        "must be greater than 0"
    );
}

void validate_rate_limiting(
    const RateLimitingConfig &rate_limiting,
    std::vector<std::string> &errors
) {
    if (find_rate_limit_algorithm(rate_limiting.algorithm) == nullptr) {
        errors.push_back(std::format(
            "rate_limiting.algorithm: unknown algorithm \"{}\" (available: {})",
            rate_limiting.algorithm,
            rate_limit_algorithm_names()
        ));
    }

    if (rate_limiting.api_key_header.empty()) {
        errors.emplace_back("rate_limiting.api_key_header: must not be empty");
    }

    if (!(std::ranges::all_of(rate_limiting.api_key_header, [](unsigned char c) {
            return c > 32 && c < 127 && c != ':';
        }))) {
        errors.emplace_back("rate_limiting.api_key_header: must be a valid HTTP header name");
    }
}

void validate_load_balancing(
    const LoadBalancingConfig &load_balancing,
    std::vector<std::string> &errors
) {
    if (find_load_balancer(load_balancing.algorithm) == nullptr) {
        errors.push_back(std::format(
            "load_balancing.algorithm: unknown algorithm \"{}\" (available: {})",
            load_balancing.algorithm,
            load_balancer_names()
        ));
    }
}

void validate_route(
    const Route &route,
    std::size_t index,
    std::unordered_set<std::string_view> &names,
    std::unordered_set<std::string_view> &prefixes,
    std::vector<std::string> &errors
) {
    const std::string where = route.name.empty()
                                  ? std::format("routes[{}]", index)
                                  : std::format("routes[{}] ({})", index, route.name);

    const auto error = [&](std::string_view message) {
        errors.push_back(std::format("{}: {}", where, message));
    };

    if (route.name.empty()) {
        error("name must not be empty");
    } else if (!is_valid_route_name(route.name)) {
        error("name may contain only latin letters, digits, '-' and '_'");
    } else if (!names.insert(route.name).second) {
        error("duplicate route name");
    }

    if (!is_valid_path_prefix(route.prefix)) {
        error(
            std::format("prefix \"{}\" must start with '/' and must not end with '/'", route.prefix)
        );
    } else if (!prefixes.insert(route.prefix).second) {
        error(std::format("duplicate prefix \"{}\"", route.prefix));
    }

    if (!route.strip_prefix.empty()) {
        if (route.strip_prefix == "/" || !is_valid_path_prefix(route.strip_prefix)) {
            error(std::format(
                "strip_prefix \"{}\" must start with '/', must not end with '/' and must not be "
                "\"/\"",
                route.strip_prefix
            ));
        } else if (!path_has_prefix(route.prefix, route.strip_prefix)) {
            error(std::format(
                "strip_prefix \"{}\" is not a prefix of \"{}\"",
                route.strip_prefix,
                route.prefix
            ));
        }
    }

    for (const std::string &method : route.methods) {
        if (std::ranges::find(known_methods, method) == known_methods.end()) {
            error(std::format(
                "unknown method \"{}\" (methods are upper-case: GET, POST, ...)",
                method
            ));
        }
    }

    if (route.timeouts.connect <= std::chrono::milliseconds::zero()) {
        error("connect_timeout_ms must be greater than 0");
    }
    if (route.timeouts.response <= std::chrono::milliseconds::zero()) {
        error("timeout_ms must be greater than 0");
    }

    for (std::size_t i = 0; i < route.rate_limits.size(); ++i) {
        const RateLimitParams &params = route.rate_limits[i].params;

        if (!(params.rate >= min_rate && params.rate <= max_rate)) {
            error(std::format(
                "rate_limits[{}].rate must be between {:.4f} and {:.0f}",
                i,
                min_rate,
                max_rate
            ));
        }
        if (params.burst == 0) {
            error(std::format("rate_limits[{}].burst must be greater than 0", i));
        }
    }

    if (route.upstreams.empty()) {
        error("at least one upstream is required");
    }
}

} // namespace

std::vector<std::string> validate_config(const Config &config) {
    std::vector<std::string> errors;

    validate_server(config.server, errors);

    validate_rate_limiting(config.rate_limiting, errors);
    validate_load_balancing(config.load_balancing, errors);

    if (config.routes.empty()) {
        errors.emplace_back("routes: at least one route is required");
    }

    std::unordered_set<std::string_view> names;
    std::unordered_set<std::string_view> prefixes;

    for (std::size_t i = 0; i < config.routes.size(); ++i) {
        validate_route(config.routes[i], i, names, prefixes, errors);
    }

    return errors;
}

} // namespace gateway::core