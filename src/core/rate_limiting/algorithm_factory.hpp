#pragma once

#include <memory>

#include "core/clock.hpp"
#include "core/rate_limiting/algorithm.hpp"
#include "core/rate_limiting/rate_limit.hpp"

namespace gateway::core {

std::unique_ptr<RateLimitAlgorithm> make_rate_limit_algorithm(
    RateLimitAlgorithmKind kind,
    const RateLimitParams &params,
    Clock::time_point now
);

}