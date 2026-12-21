#include "core/rate_limiting/algorithms/token_bucket.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>

namespace gateway::core {

TokenBucket::TokenBucket(const RateLimitParams &params, Clock::time_point now)
    : rate_(params.rate), capacity_(static_cast<double>(params.burst)), tokens_(capacity_),
      last_refill_(now) {}

void TokenBucket::refill(Clock::time_point now) {
    if (now <= last_refill_) {
        return;
    }

    const std::chrono::duration<double> elapsed = now - last_refill_;
    tokens_ = std::min(capacity_, tokens_ + elapsed.count() * rate_);
    last_refill_ = now;
}

LimitDecision TokenBucket::peek(Clock::time_point now) {
    refill(now);

    if (tokens_ >= 1.0) {
        return {
            .allowed = true,
            .remaining = static_cast<std::size_t>(tokens_ - 1.0),
            .retry_after = std::chrono::milliseconds::zero(),
        };
    }

    const double wait_ms = (1.0 - tokens_) / rate_ * 1000.0;
    return {
        .allowed = false,
        .remaining = 0,
        .retry_after = std::chrono::milliseconds(static_cast<long long>(std::ceil(wait_ms))),
    };
}

void TokenBucket::consume() { tokens_ -= 1.0; }

} // namespace gateway::core