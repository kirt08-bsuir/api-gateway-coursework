#include "core/load_balancing/upstream_selector.hpp"

#include <cstddef>
#include <mutex>

namespace gateway::core {

UpstreamSelector::UpstreamSelector(LoadBalancerFactory create_balancer)
    : create_balancer_(create_balancer) {}

std::vector<const Upstream *> UpstreamSelector::order(const Route &route) {
    const std::size_t count = route.upstreams.size();

    const std::lock_guard lock(mutex_);

    auto [it, inserted] = balancers_.try_emplace(route.name);
    if (inserted) {
        it->second = create_balancer_(count);
    }

    const std::size_t first = it->second->pick();

    std::vector<const Upstream *> result;
    result.reserve(count);

    for (std::size_t i = 0; i < count; ++i) {
        result.push_back(&route.upstreams[(first + i) % count]);
    }
    return result;
}

} // namespace gateway::core