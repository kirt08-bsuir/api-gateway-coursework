#pragma once

#include <memory>
#include <string_view>

#include "core/load_balancing/algorithm.hpp"

namespace gateway::core {

using LoadBalancerFactory = std::unique_ptr<LoadBalancer> (*)(std::size_t upstream_count);

// nullptr: there is no algorithm with this name
LoadBalancerFactory find_load_balancer(std::string_view name);

// "round_robin, least_connections" - for error messages
std::string load_balancer_names();

} // namespace gateway::core