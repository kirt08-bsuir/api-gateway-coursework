#pragma once

#include <chrono>
#include <cstddef>

#include "core/clock.hpp"

namespace gateway::core {

// Algorithms the gateway knows (`rate_limiting.algorithm` in YAML)
enum class RateLimitAlgorithmKind {
    TokenBucket,
};

struct LimitDecision {
    bool allowed = true;
    std::size_t remaining = 0;
    std::chrono::milliseconds retry_after{0};
};

class RateLimitAlgorithm {
public:
    virtual ~RateLimitAlgorithm() = default;

    // Would one request pass at `now`? Does NOT spend anything
    virtual LimitDecision peek(Clock::time_point now) = 0;

    // Spend one request. Call only right after peek() returned allowed
    virtual void consume() = 0;
};

}; // namespace gateway::core