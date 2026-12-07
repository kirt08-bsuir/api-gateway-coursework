#include "core/rate_limiting/algorithm_factory.hpp"

#include <memory>

#include "core/rate_limiting/algorithms/token_bucket.hpp"

namespace gateway::core {

std::unique_ptr<RateLimitAlgorithm> make_rate_limit_algorithm(
    RateLimitAlgorithmKind kind,
    const RateLimitParams &params,
    Clock::time_point now
) {
    switch (kind) {
    case RateLimitAlgorithmKind::TokenBucket:
        return std::make_unique<TokenBucket>(params, now);
    }

    return nullptr;
}

} // namespace gateway::core