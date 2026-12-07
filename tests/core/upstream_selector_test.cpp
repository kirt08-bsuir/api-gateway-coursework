#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "core/load_balancing/upstream_selector.hpp"

namespace gateway::core {

namespace {

using Ports = std::vector<std::uint16_t>;

Route route_with_ports(std::string name, const Ports &ports) {
    Route route;
    route.name = std::move(name);
    for (const std::uint16_t port : ports) {
        route.upstreams.push_back({.host = "127.0.0.1", .port = port});
    }
    return route;
}

// ports in the order in which the gateway will try them
Ports next_order(UpstreamSelector &selector, const Route &route) {
    Ports result;
    for (const Upstream *upstream : selector.order(route)) {
        result.push_back(upstream->port);
    }
    return result;
}

TEST(UpstreamSelectorTest, RoundRobinMovesInCircle) {
    UpstreamSelector selector(find_load_balancer("round_robin"));
    const Route route = route_with_ports("api", {9000, 9001, 9002});

    EXPECT_EQ(next_order(selector, route), (Ports{9000, 9001, 9002}));
    EXPECT_EQ(next_order(selector, route), (Ports{9001, 9002, 9000}));
    EXPECT_EQ(next_order(selector, route), (Ports{9002, 9000, 9001}));
    EXPECT_EQ(next_order(selector, route), (Ports{9000, 9001, 9002}));
}

TEST(UpstreamSelectorTest, SingleUpstreamIsAlwaysChosen) {
    UpstreamSelector selector(find_load_balancer("round_robin"));
    const Route route = route_with_ports("api", {9000});

    EXPECT_EQ(next_order(selector, route), (Ports{9000}));
    EXPECT_EQ(next_order(selector, route), (Ports{9000}));
}

TEST(UpstreamSelectorTest, RoutesDoNotShareCounter) {
    UpstreamSelector selector(find_load_balancer("round_robin"));
    const Route users = route_with_ports("users", {9000, 9001});
    const Route orders = route_with_ports("orders", {9100, 9101});

    EXPECT_EQ(next_order(selector, users).front(), 9000);
    EXPECT_EQ(next_order(selector, orders).front(), 9100);
    EXPECT_EQ(next_order(selector, users).front(), 9001);
}

} // namespace

} // namespace gateway::core