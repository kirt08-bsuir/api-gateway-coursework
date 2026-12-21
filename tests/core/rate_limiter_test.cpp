#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "core/rate_limiting/rate_limiter.hpp"
#include "fake_clock.hpp"

namespace gateway::core {

namespace {

using std::chrono::milliseconds;

Route route_with(std::vector<RateLimit> limits) {
    Route route;
    route.name = "api";
    route.rate_limits = std::move(limits);
    return route;
}

RequestInfo from(std::string ip, std::string api_key = "") {
    RequestInfo request;
    request.client_ip = std::move(ip);
    request.api_key = std::move(api_key);
    return request;
}

bool allowed(RateLimiter &limiter, const Route &route, const RequestInfo &request) {
    return limiter.check(route, request)->allowed;
}

TEST(RateLimiterTest, RouteWithoutLimitsIsNotChecked) {
    FakeClock clock;
    RateLimiter limiter(find_rate_limit_algorithm("token_bucket"), clock);

    EXPECT_FALSE(limiter.check(route_with({}), from("10.0.0.1")).has_value());
    EXPECT_EQ(limiter.bucket_count(), 0);
}

TEST(RateLimiterTest, EachIpHasItsOwnBucket) {
    FakeClock clock;
    RateLimiter limiter(find_rate_limit_algorithm("token_bucket"), clock);
    const Route route = route_with({
        {.key = RateLimitKey::ClientIp, .params = {.rate = 1, .burst = 1}},
    });

    EXPECT_TRUE(allowed(limiter, route, from("10.0.0.1")));
    EXPECT_FALSE(allowed(limiter, route, from("10.0.0.1")));
    EXPECT_TRUE(allowed(limiter, route, from("10.0.0.2")));
}

TEST(RateLimiterTest, GlobalBucketIsShared) {
    FakeClock clock;
    RateLimiter limiter(find_rate_limit_algorithm("token_bucket"), clock);
    const Route route = route_with({
        {.key = RateLimitKey::Global, .params = {.rate = 1, .burst = 1}},
    });

    EXPECT_TRUE(allowed(limiter, route, from("10.0.0.1")));
    EXPECT_FALSE(allowed(limiter, route, from("10.0.0.2")));
}

TEST(RateLimiterTest, ApiKeyWithoutHeaderFallsBackToIp) {
    FakeClock clock;
    RateLimiter limiter(find_rate_limit_algorithm("token_bucket"), clock);
    const Route route = route_with({
        {.key = RateLimitKey::ApiKey, .params = {.rate = 1, .burst = 1}},
    });

    EXPECT_TRUE(allowed(limiter, route, from("10.0.0.1", "partner-A")));
    EXPECT_FALSE(allowed(limiter, route, from("10.0.0.9", "partner-A"))); // same key, other IP
    EXPECT_TRUE(allowed(limiter, route, from("10.0.0.1")));               // no key -> bucket of IP
    EXPECT_FALSE(allowed(limiter, route, from("10.0.0.1")));
}

TEST(RateLimiterTest, BucketNamesDoNotCollide) {
    const RequestInfo no_key = from("10.0.0.1");

    // api_key without header and client_ip on the same route -> different buckets
    EXPECT_NE(
        bucket_name("api", 0, RateLimitKey::ApiKey, no_key),
        bucket_name("api", 1, RateLimitKey::ClientIp, no_key)
    );
    // a key that looks like an IP does not get into the IP bucket
    EXPECT_NE(
        bucket_name("api", 0, RateLimitKey::ApiKey, from("10.0.0.1", "10.0.0.1")),
        bucket_name("api", 0, RateLimitKey::ApiKey, no_key)
    );
}

TEST(RateLimiterTest, DeniedRequestDoesNotSpendOtherLimits) {
    FakeClock clock;
    RateLimiter limiter(find_rate_limit_algorithm("token_bucket"), clock);
    const Route route = route_with({
        {.key = RateLimitKey::ClientIp, .params = {.rate = 1, .burst = 1}},
        {.key = RateLimitKey::Global, .params = {.rate = 1, .burst = 3}},
    });

    EXPECT_TRUE(allowed(limiter, route, from("10.0.0.1")));  // global: 3 -> 2
    EXPECT_FALSE(allowed(limiter, route, from("10.0.0.1"))); // denied by IP, global stays 2
    EXPECT_TRUE(allowed(limiter, route, from("10.0.0.2")));  // global: 2 -> 1
    EXPECT_TRUE(allowed(limiter, route, from("10.0.0.3")));  // global: 1 -> 0
    EXPECT_FALSE(allowed(limiter, route, from("10.0.0.4"))); // global is empty
}

TEST(RateLimiterTest, ReportsMostRestrictiveLimit) {
    FakeClock clock;
    RateLimiter limiter(find_rate_limit_algorithm("token_bucket"), clock);
    const Route route = route_with({
        {.key = RateLimitKey::ClientIp, .params = {.rate = 1, .burst = 2}},
        {.key = RateLimitKey::Global, .params = {.rate = 0.5, .burst = 10}},
    });

    const RateLimitResult first = *limiter.check(route, from("10.0.0.1"));
    EXPECT_TRUE(first.allowed);
    EXPECT_EQ(first.limit, 2);     // the IP limit is the tightest
    EXPECT_EQ(first.remaining, 1); // min(2-1, 10-1)

    limiter.check(route, from("10.0.0.1"));
    const RateLimitResult denied = *limiter.check(route, from("10.0.0.1"));
    EXPECT_FALSE(denied.allowed);
    EXPECT_EQ(denied.remaining, 0);
    EXPECT_EQ(denied.retry_after, milliseconds(1000)); // IP bucket: 1 token per second
}

TEST(RateLimiterTest, BucketsRefillWithTime) {
    FakeClock clock;
    RateLimiter limiter(find_rate_limit_algorithm("token_bucket"), clock);
    const Route route = route_with({
        {.key = RateLimitKey::ClientIp, .params = {.rate = 1, .burst = 1}},
    });

    ASSERT_TRUE(allowed(limiter, route, from("10.0.0.1")));
    ASSERT_FALSE(allowed(limiter, route, from("10.0.0.1")));

    clock.advance(milliseconds(1000));
    EXPECT_TRUE(allowed(limiter, route, from("10.0.0.1")));
}

} // namespace

} // namespace gateway::core