#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "core/clock.hpp"
#include "core/rate_limiting/algorithm.hpp"
#include "core/rate_limiting/rate_limit.hpp"

namespace gateway::core {

// Pointer to a function that creates a fresh state for a new key
using RateLimitAlgorithmFactory =
    std::unique_ptr<RateLimitAlgorithm> (*)(const RateLimitParams &params, Clock::time_point now);

// nullptr: there is no algorithm with this name
RateLimitAlgorithmFactory find_rate_limit_algorithm(std::string_view name);

// "token_bucket, sliding_window" - for error messages
std::string rate_limit_algorithm_names();

} // namespace gateway::core