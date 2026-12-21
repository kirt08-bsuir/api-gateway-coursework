#pragma once

#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

#include "core/address.hpp"
#include "core/route.hpp"

namespace gateway::core {

struct ServerConfig {
    HostPort listen{.host = "0.0.0.0", .port = 8000};
    std::size_t threads = 1;

    std::size_t max_connections = 10000;
    std::size_t max_header_bytes = 16 * 1024;
    std::size_t max_body_bytes = 10 * 1024 * 1024;

    std::chrono::milliseconds idle_timeout{60000};
    std::chrono::milliseconds header_read_timeout{10000};
    std::chrono::milliseconds body_read_timeout{30000};
    std::chrono::milliseconds write_timeout{30000};
};

struct RateLimitingConfig {
    std::string algorithm = "token_bucket";
    std::string api_key_header = "X-API-Key";
};

struct LoadBalancingConfig {
    std::string algorithm = "round_robin";
};

struct UpstreamPoolConfig {
    std::chrono::milliseconds idle_timeout{4000};
};

struct MonitoringConfig {
    HostPort listen{.host = "0.0.0.0", .port = 9090};
};

struct Config {
    ServerConfig server{};
    RateLimitingConfig rate_limiting{};
    LoadBalancingConfig load_balancing{};
    UpstreamPoolConfig upstream_pool{};
    MonitoringConfig monitoring{};
    std::vector<Route> routes{};
};

} // namespace gateway::core