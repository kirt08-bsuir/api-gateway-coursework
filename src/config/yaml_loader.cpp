#include "config/yaml_loader.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <format>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#include <yaml-cpp/yaml.h>

#include "core/config.hpp"
#include "core/rate_limiting/rate_limit.hpp"

namespace gateway::config {

namespace {

[[noreturn]] void fail(const YAML::Node &node, std::string_view path, std::string_view message) {
    const YAML::Mark mark = node.Mark(); // current position of node inside YAML-tree
    if (mark.is_null()) {
        throw ConfigError(std::format("{}: {}", path, message));
    }

    throw ConfigError(
        std::format("line {}, column {}: {}: {}", mark.line + 1, mark.column + 1, path, message)
    );
}

std::string join_path(std::string_view parent_path, std::string_view key) {
    return std::format("{}.{}", parent_path, key);
}

void check_keys(
    const YAML::Node &map,
    std::string_view path,
    std::initializer_list<std::string_view> allowed
) {
    for (const auto &item : map) {
        if (!item.first.IsScalar()) {
            fail(item.first, path, "map key must be a string");
        }

        const std::string key = item.first.as<std::string>();
        if (std::ranges::find(allowed, key) == allowed.end()) {
            fail(item.first, join_path(path, key), "unknown key");
        }
    }
}

YAML::Node required_node(
    const YAML::Node &parent,
    std::string_view parent_path,
    std::string_view key
) {
    const YAML::Node node = parent[key];

    if (!node.IsDefined()) {
        fail(parent, join_path(parent_path, key), "required key is missing");
    }
    return node;
}

std::string required_string(
    const YAML::Node &parent,
    std::string_view parent_path,
    std::string_view key
) {
    const YAML::Node node = required_node(parent, parent_path, key);
    if (!node.IsScalar()) {
        fail(node, join_path(parent_path, key), "expected a string");
    }
    return node.as<std::string>();
}

std::string optional_string(
    const YAML::Node &parent,
    std::string_view parent_path,
    std::string_view key
) {
    const YAML::Node node = parent[key];
    if (!node.IsDefined() || node.IsNull()) {
        return "";
    }
    if (!node.IsScalar()) {
        fail(node, join_path(parent_path, key), "expected a string");
    }
    return node.as<std::string>();
}

std::vector<std::string> optional_string_list(
    const YAML::Node &parent,
    std::string_view parent_path,
    std::string_view key
) {
    const YAML::Node node = parent[key];
    const std::string path = join_path(parent_path, key);
    if (!node.IsDefined() || node.IsNull()) {
        return {};
    }
    if (!node.IsSequence()) {
        fail(node, path, "expected a list");
    }

    std::vector<std::string> result;
    result.reserve(node.size());

    for (std::size_t i = 0; i < node.size(); ++i) {
        const YAML::Node item = node[i];
        if (!item.IsScalar()) {
            fail(item, std::format("{}[{}]", path, i), "expected a string");
        }
        result.push_back(item.as<std::string>());
    }
    return result;
}

std::size_t optional_size(
    const YAML::Node &parent,
    std::string_view parent_path,
    std::string_view key,
    std::size_t default_value
) {
    const YAML::Node node = parent[key];
    if (!node.IsDefined() || node.IsNull()) {
        return default_value;
    }

    std::size_t value = 0;
    if (!YAML::convert<std::size_t>::decode(node, value)) {
        fail(node, join_path(parent_path, key), "expected a non-negative integer");
    }

    return value;
}

std::chrono::milliseconds optional_milliseconds(
    const YAML::Node &parent,
    std::string_view parent_path,
    std::string_view key,
    std::chrono::milliseconds default_value
) {
    const std::size_t value =
        optional_size(parent, parent_path, key, static_cast<std::size_t>(default_value.count()));
    return std::chrono::milliseconds(value);
}

core::HostPort optional_host_port(
    const YAML::Node &parent,
    std::string_view parent_path,
    std::string_view key,
    const core::HostPort &default_value
) {
    if (!parent[key].IsDefined()) {
        return default_value;
    }

    const std::string text = required_string(parent, parent_path, key);
    const std::optional<core::HostPort> host_port = core::parse_host_port(text);
    if (!host_port) {
        fail(
            parent[key],
            join_path(parent_path, key),
            std::format("expected host:port, got \"{}\"", text)
        );
    }
    return *host_port;
}

template <typename T> constexpr std::string_view default_expected_name() {
    if constexpr (std::is_unsigned_v<T>) {
        return "a non-negative integer";
    } else if constexpr (std::is_integral_v<T>) {
        return "an integer";
    } else if constexpr (std::is_floating_point_v<T>) {
        return "a number";
    } else {
        return "a valid value";
    }
}

template <typename T>
T required_number(
    const YAML::Node &parent,
    std::string_view parent_path,
    std::string_view key,
    std::string_view expected = default_expected_name<T>()
) {
    const YAML::Node node = required_node(parent, parent_path, key);

    T value{};
    if (!YAML::convert<T>::decode(node, value)) {
        fail(node, join_path(parent_path, key), std::format("expected {}", expected));
    }

    return value;
}

core::RateLimitKey parse_rate_limit_key(const YAML::Node &limit, std::string_view limit_path) {
    const std::string key = required_string(limit, limit_path, "key");

    if (key == "client_ip") {
        return core::RateLimitKey::ClientIp;
    }
    if (key == "api_key") {
        return core::RateLimitKey::ApiKey;
    }
    if (key == "global") {
        return core::RateLimitKey::Global;
    }

    fail(
        limit["key"],
        join_path(limit_path, "key"),
        std::format("expected client_ip, api_key or global, got \"{}\"", key)
    );
}

// here we parse `rate_limits` block inside route
std::vector<core::RateLimit> parse_rate_limits(
    const YAML::Node &route,
    std::string_view route_path
) {
    const YAML::Node list = route["rate_limits"];
    const std::string path = join_path(route_path, "rate_limits");
    if (!list.IsDefined() || list.IsNull()) {
        return {};
    }
    if (!list.IsSequence()) {
        fail(list, path, "expected a list");
    }

    std::vector<core::RateLimit> result;
    result.reserve(list.size());

    for (std::size_t i = 0; i < list.size(); ++i) {
        const YAML::Node item = list[i];
        const std::string item_path = std::format("{}[{}]", path, i);

        if (!item.IsMap()) {
            fail(item, item_path, "expected a mapping");
        }
        check_keys(item, item_path, {"key", "rate", "burst"});

        result.push_back({
            .key = parse_rate_limit_key(item, item_path),
            .params =
                {
                    .rate = required_number<double>(item, item_path, "rate"),
                    .burst = required_number<std::size_t>(item, item_path, "burst"),
                },
        });
    }
    return result;
}

std::vector<core::Upstream> parse_upstreams(const YAML::Node &route, std::string_view route_path) {
    const std::string path = join_path(route_path, "upstreams");
    const YAML::Node list = required_node(route, route_path, "upstreams");
    if (!list.IsSequence()) {
        fail(list, path, "expected a list");
    }

    std::vector<core::Upstream> result;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const YAML::Node item = list[i];
        const std::string item_path = std::format("{}[{}]", path, i);
        if (!item.IsScalar()) {
            fail(item, item_path, "expected a string");
        }

        const std::string url = item.as<std::string>();
        std::optional<core::Upstream> upstream = core::parse_upstream_url(url);
        if (!upstream) {
            fail(item, item_path, std::format("expected http://host:port, got \"{}\"", url));
        }
        result.push_back(std::move(*upstream));
    }
    return result;
}

core::Route parse_route(const YAML::Node &node, std::string_view path) {
    if (!node.IsMap()) {
        fail(node, path, "expected a mapping");
    }
    check_keys(
        node,
        path,
        {
            "name",
            "match",
            "strip_prefix",
            "upstreams",
            "timeout_ms",
            "connect_timeout_ms",
            "rate_limits",
        }
    );

    const std::string match_path = join_path(path, "match");
    const YAML::Node match = required_node(node, path, "match");
    if (!match.IsMap()) {
        fail(match, match_path, "expected a mapping");
    }
    check_keys(match, match_path, {"prefix", "methods"});

    const core::UpstreamTimeouts defaults{};

    return core::Route{
        .name = required_string(node, path, "name"),
        .prefix = required_string(match, match_path, "prefix"),
        .methods = optional_string_list(match, match_path, "methods"),
        .strip_prefix = optional_string(node, path, "strip_prefix"),
        .upstreams = parse_upstreams(node, path),
        .timeouts =
            {
                .connect =
                    optional_milliseconds(node, path, "connect_timeout_ms", defaults.connect),
                .response = optional_milliseconds(node, path, "timeout_ms", defaults.response),
            },
        .rate_limits = parse_rate_limits(node, path),
    };
}

core::ServerConfig parse_server(const YAML::Node &node) {
    core::ServerConfig server;
    if (!node.IsDefined() || node.IsNull()) {
        return server;
    }

    if (!node.IsMap()) {
        fail(node, "server", "expected a mapping");
    }
    check_keys(
        node,
        "server",
        {
            "listen",
            "threads",
            "max_connections",
            "max_header_bytes",
            "max_body_bytes",
            "idle_timeout_ms",
            "header_read_timeout_ms",
            "body_read_timeout_ms",
            "write_timeout_ms",
        }
    );

    server.listen = optional_host_port(node, "server", "listen", server.listen);

    server.threads = optional_size(node, "server", "threads", server.threads);

    server.max_connections =
        optional_size(node, "server", "max_connections", server.max_connections);
    server.max_header_bytes =
        optional_size(node, "server", "max_header_bytes", server.max_header_bytes);
    server.max_body_bytes = optional_size(node, "server", "max_body_bytes", server.max_body_bytes);

    server.idle_timeout =
        optional_milliseconds(node, "server", "idle_timeout_ms", server.idle_timeout);
    server.header_read_timeout =
        optional_milliseconds(node, "server", "header_read_timeout_ms", server.header_read_timeout);
    server.body_read_timeout =
        optional_milliseconds(node, "server", "body_read_timeout_ms", server.body_read_timeout);
    server.write_timeout =
        optional_milliseconds(node, "server", "write_timeout_ms", server.write_timeout);

    return server;
}

// here we parse separeted root section
core::RateLimitingConfig parse_rate_limiting(const YAML::Node &node) {
    core::RateLimitingConfig rate_limiting;

    // default values
    if (!node.IsDefined() || node.IsNull()) {
        return rate_limiting;
    }

    if (!node.IsMap()) {
        fail(node, "rate_limiting", "expected a mapping");
    }

    check_keys(node, "rate_limiting", {"algorithm", "api_key_header"});

    if (node["algorithm"].IsDefined()) {
        rate_limiting.algorithm = required_string(node, "rate_limiting", "algorithm");
    }

    if (node["api_key_header"].IsDefined()) {
        rate_limiting.api_key_header = required_string(node, "rate_limiting", "api_key_header");
    }

    return rate_limiting;
}

core::LoadBalancingConfig parse_load_balancing(const YAML::Node &node) {
    core::LoadBalancingConfig load_balancing;
    if (!node.IsDefined() || node.IsNull()) {
        return load_balancing;
    }

    if (!node.IsMap()) {
        fail(node, "load_balancing", "expected a mapping");
    }
    check_keys(node, "load_balancing", {"algorithm"});

    if (node["algorithm"].IsDefined()) {
        load_balancing.algorithm = required_string(node, "load_balancing", "algorithm");
    }

    return load_balancing;
}

core::UpstreamPoolConfig parse_upstream_pool(const YAML::Node &node) {
    core::UpstreamPoolConfig pool;
    if (!node.IsDefined() || node.IsNull()) {
        return pool;
    }

    if (!node.IsMap()) {
        fail(node, "upstream_pool", "expected a mapping");
    }
    check_keys(node, "upstream_pool", {"idle_timeout_ms"});

    pool.idle_timeout =
        optional_milliseconds(node, "upstream_pool", "idle_timeout_ms", pool.idle_timeout);

    return pool;
}

core::MonitoringConfig parse_monitoring(const YAML::Node &node) {
    core::MonitoringConfig monitoring;
    if (!node.IsDefined() || node.IsNull()) {
        return monitoring;
    }

    if (!node.IsMap()) {
        fail(node, "monitoring", "expected a mapping");
    }
    check_keys(node, "monitoring", {"listen"});

    monitoring.listen = optional_host_port(node, "monitoring", "listen", monitoring.listen);

    return monitoring;
}

core::Config parse_config(const YAML::Node &root) {
    if (!root.IsMap()) {
        fail(root, "config", "expected a mapping with keys 'server' and 'routes'");
    }
    check_keys(
        root,
        "config",
        {"server", "rate_limiting", "load_balancing", "upstream_pool", "monitoring", "routes"}
    );

    core::Config config;
    config.server = parse_server(root["server"]);
    config.rate_limiting = parse_rate_limiting(root["rate_limiting"]);
    config.load_balancing = parse_load_balancing(root["load_balancing"]);
    config.upstream_pool = parse_upstream_pool(root["upstream_pool"]);
    config.monitoring = parse_monitoring(root["monitoring"]);

    const YAML::Node routes = required_node(root, "config", "routes");
    if (!routes.IsSequence()) {
        fail(routes, "routes", "expected a list");
    }
    for (std::size_t i = 0; i < routes.size(); ++i) {
        config.routes.push_back(parse_route(routes[i], std::format("routes[{}]", i)));
    }

    return config;
}

} // namespace

core::Config load_config_file(const std::string &path) {
    try {
        return parse_config(YAML::LoadFile(path));
    } catch (const YAML::BadFile &) {
        throw ConfigError("can not open file");
    } catch (const YAML::Exception &e) {
        throw ConfigError(e.what());
    }
}

} // namespace gateway::config