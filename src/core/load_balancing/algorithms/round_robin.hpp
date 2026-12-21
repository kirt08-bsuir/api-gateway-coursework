#pragma once

#include <cstddef>

#include "core/load_balancing/algorithm.hpp"

namespace gateway::core {

class RoundRobin final : public LoadBalancer {
public:
    explicit RoundRobin(std::size_t upstream_count) : upstream_count_(upstream_count) {}

    std::size_t pick() override {
        const std::size_t current = next_;
        next_ = (next_ + 1) % upstream_count_;
        return current;
    }

private:
    std::size_t upstream_count_;
    std::size_t next_ = 0;
};

} // namespace gateway::core