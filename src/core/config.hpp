#pragma once

#include <chrono>
#include <cstddef>
#include <vector>

#include "core/address.hpp"
#include "core/route.hpp"

namespace gateway::core {

struct ServerConfig {
    HostPort listen{.host = "0.0.0.0", .port = 8000};

    std::size_t max_connections = 10000;
    std::size_t max_header_bytes = 16 * 1024;
    std::size_t max_body_bytes = 10 * 1024 * 1024;

    std::chrono::milliseconds idle_timeout{60000};
    std::chrono::milliseconds header_read_timeout{10000};
    std::chrono::milliseconds body_read_timeout{30000};
    std::chrono::milliseconds write_timeout{30000};
};

struct Config {
    ServerConfig server{};
    std::vector<Route> routes{};
};

} // namespace gateway::core