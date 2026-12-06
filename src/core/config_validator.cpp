#include "core/config_validator.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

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

    if (route.upstreams.empty()) {
        error("at least one upstream is required");
    } else if (route.upstreams.size() > 1) {
        error("only one upstream is supported for now (load balancing is not implemented yet)");
    }
}

} // namespace

std::vector<std::string> validate_config(const Config &config) {
    std::vector<std::string> errors;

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