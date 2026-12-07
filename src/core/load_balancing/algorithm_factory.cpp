#include "core/load_balancing/algorithm_factory.hpp"

#include <array>
#include <memory>

#include "core/load_balancing/algorithms/round_robin.hpp"

namespace gateway::core {

namespace {

template <typename Balancer> std::unique_ptr<LoadBalancer> create(std::size_t upstream_count) {
    return std::make_unique<Balancer>(upstream_count);
}

struct BalancerEntry {
    std::string_view name;
    LoadBalancerFactory factory;
};

constexpr std::array balancers{
    BalancerEntry{"round_robin", create<RoundRobin>},
};

} // namespace

LoadBalancerFactory find_load_balancer(std::string_view name) {
    for (const BalancerEntry &entry : balancers) {
        if (entry.name == name) {
            return entry.factory;
        }
    }
    return nullptr;
}

std::string load_balancer_names() {
    std::string result;
    for (const BalancerEntry &entry : balancers) {
        if (!result.empty()) {
            result += ", ";
        }
        result += entry.name;
    }
    return result;
}

} // namespace gateway::core