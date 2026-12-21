#pragma once

#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/load_balancing/algorithm.hpp"
#include "core/load_balancing/algorithm_factory.hpp"
#include "core/route.hpp"
#include "core/upstream.hpp"

namespace gateway::core {

class UpstreamSelector {
public:
    explicit UpstreamSelector(LoadBalancerFactory create_balancer);

    // First - the upstream chosen by the balancer, then the others in a circle:
    // they are used only if the connection to the previous one failed.
    // Pointers are valid while the route is alive.
    std::vector<const Upstream *> order(const Route &route);

private:
    LoadBalancerFactory create_balancer_;
    std::mutex mutex_;
    std::unordered_map<std::string, std::unique_ptr<LoadBalancer>> balancers_;
};

} // namespace gateway::core