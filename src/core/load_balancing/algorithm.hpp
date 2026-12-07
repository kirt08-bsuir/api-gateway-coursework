#pragma once

#include <cstddef>

namespace gateway::core {

class LoadBalancer {
public:
    virtual ~LoadBalancer() = default;

    virtual std::size_t pick() = 0;
};

} // namespace gateway::core