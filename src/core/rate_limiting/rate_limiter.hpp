#pragma once

#include <chrono>
#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "core/clock.hpp"
#include "core/rate_limiting/algorithm.hpp"
#include "core/rate_limiting/algorithm_factory.hpp"
#include "core/rate_limiting/rate_limit.hpp"
#include "core/request_info.hpp"
#include "core/route.hpp"

namespace gateway::core {

struct RateLimitResult {
    bool allowed = true;
    std::size_t limit = 0;
    std::size_t remaining = 0;
    std::chrono::milliseconds retry_after{0};
};

std::string bucket_name(
    std::string_view route_name,
    std::size_t limit_index,
    RateLimitKey key,
    const RequestInfo &request
);

class RateLimiter {
public:
    RateLimiter(RateLimitAlgorithmFactory create_algorithm, const Clock &clock);

    // nullopt: the route has no limits (no X-RateLimit-* headers)
    std::optional<RateLimitResult> check(const Route &route, const RequestInfo &request);

    std::size_t bucket_count() const { return buckets_.size(); }

private:
    RateLimitAlgorithm &bucket_for(const std::string &name, const RateLimitParams &params);

    RateLimitAlgorithmFactory create_algorithm_;
    const Clock &clock_;
    std::mutex mutex_;
    std::unordered_map<std::string, std::unique_ptr<RateLimitAlgorithm>> buckets_;
};

} // namespace gateway::core