#include "config/yaml_loader.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <yaml-cpp/yaml.h>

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
    check_keys(node, path, {"name", "match", "strip_prefix", "upstreams"});

    const std::string match_path = join_path(path, "match");
    const YAML::Node match = required_node(node, path, "match");
    if (!match.IsMap()) {
        fail(match, match_path, "expected a mapping");
    }
    check_keys(match, match_path, {"prefix", "methods"});

    return core::Route{
        .name = required_string(node, path, "name"),
        .prefix = required_string(match, match_path, "prefix"),
        .methods = optional_string_list(match, match_path, "methods"),
        .strip_prefix = optional_string(node, path, "strip_prefix"),
        .upstreams = parse_upstreams(node, path),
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
    check_keys(node, "server", {"listen"});

    if (node["listen"].IsDefined()) {
        const std::string listen = required_string(node, "server", "listen");
        const std::optional<core::HostPort> host_port = core::parse_host_port(listen);
        if (!host_port) {
            fail(
                node["listen"],
                "server.listen",
                std::format("expected host:port, got \"{}\"", listen)
            );
        }
        server.listen = *host_port;
    }
    return server;
}

core::Config parse_config(const YAML::Node &root) {
    if (!root.IsMap()) {
        fail(root, "config", "expected a mapping with keys 'server' and 'routes'");
    }
    check_keys(root, "config", {"server", "routes"});

    core::Config config;
    config.server = parse_server(root["server"]);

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