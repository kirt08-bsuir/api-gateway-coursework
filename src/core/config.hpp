#pragma once

#include <vector>

#include "core/address.hpp"
#include "core/route.hpp"

namespace gateway::core {

struct ServerConfig {
    HostPort listen{.host = "0.0.0.0", .port = 8000};
};

struct Config {
    ServerConfig server{};
    std::vector<Route> routes{};
};

} // namespace gateway::core