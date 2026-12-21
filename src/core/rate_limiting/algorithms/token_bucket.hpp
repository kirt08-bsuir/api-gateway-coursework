#pragma once

#include "core/clock.hpp"
#include "core/rate_limiting/algorithm.hpp"
#include "core/rate_limiting/rate_limit.hpp"

namespace gateway::core {

class TokenBucket final : public RateLimitAlgorithm {
public:
    TokenBucket(const RateLimitParams &params, Clock::time_point now);

    LimitDecision peek(Clock::time_point now) override;
    void consume() override;

private:
    void refill(Clock::time_point now);

    double rate_;
    double capacity_; // max tokens (= burst)
    double tokens_;   // current tokens amount
    Clock::time_point last_refill_;
};

} // namespace gateway::core