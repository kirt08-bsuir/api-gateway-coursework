#include "core/rate_limiting/rate_limiter.hpp"

#include <format>
#include <mutex>
#include <vector>

#include "core/rate_limiting/algorithm_factory.hpp"

namespace gateway::core {

std::string bucket_name(
    std::string_view route_name,
    std::size_t limit_index,
    RateLimitKey key,
    const RequestInfo &request
) {
    switch (key) {
    case RateLimitKey::ClientIp:
        return std::format("{}#{}:ip:{}", route_name, limit_index, request.client_ip);

    case RateLimitKey::ApiKey:
        if (request.api_key.empty()) { // no header -> limiting using IP
            return std::format("{}#{}:ip:{}", route_name, limit_index, request.client_ip);
        }
        return std::format("{}#{}:key:{}", route_name, limit_index, request.api_key);

    case RateLimitKey::Global:
        return std::format("{}#{}:global", route_name, limit_index);
    }
    return ""; // unreachable
}

RateLimiter::RateLimiter(RateLimitAlgorithmFactory create_algorithm, const Clock &clock)
    : create_algorithm_(create_algorithm), clock_(clock) {}

// find the bucket or create it with the chosen algorithm
RateLimitAlgorithm &RateLimiter::bucket_for(
    const std::string &name,
    const RateLimitParams &params
) {
    auto [it, inserted] = buckets_.try_emplace(name);

    if (inserted) {
        it->second = create_algorithm_(params, clock_.now());
    }

    return *it->second;
}

std::optional<RateLimitResult> RateLimiter::check(const Route &route, const RequestInfo &request) {
    if (route.rate_limits.empty()) {
        return std::nullopt;
    }

    const std::lock_guard lock(mutex_);

    const Clock::time_point now = clock_.now();

    // Phase 1: ask every bucket, spend nothing
    std::vector<RateLimitAlgorithm *> buckets;
    buckets.reserve(route.rate_limits.size());

    RateLimitResult result{.allowed = true, .limit = 0, .remaining = 0};
    bool first = true;

    for (std::size_t i = 0; i < route.rate_limits.size(); ++i) {
        const RateLimit &limit = route.rate_limits[i];
        RateLimitAlgorithm &bucket =
            bucket_for(bucket_name(route.name, i, limit.key, request), limit.params);
        buckets.push_back(&bucket);

        const LimitDecision decision = bucket.peek(now);

        if (!decision.allowed) {
            if (result.allowed || decision.retry_after > result.retry_after) {
                result.limit = limit.params.burst;
                result.retry_after = decision.retry_after;
            }

            result.allowed = false;
            result.remaining = 0;
        } else if (result.allowed && (first || decision.remaining < result.remaining)) {
            result.limit = limit.params.burst;
            result.remaining = decision.remaining;
        }

        first = false;
    }

    // Phase 2: diminish the amount of tokens in each bucket
    if (result.allowed) {
        for (RateLimitAlgorithm *bucket : buckets) {
            bucket->consume();
        }
    }

    return result;
}

} // namespace gateway::core