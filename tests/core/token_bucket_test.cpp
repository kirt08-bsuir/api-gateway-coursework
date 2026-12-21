#include <gtest/gtest.h>

#include <chrono>

#include "core/rate_limiting/algorithms/token_bucket.hpp"
#include "fake_clock.hpp"

namespace gateway::core {

namespace {

using std::chrono::milliseconds;

bool take(TokenBucket &bucket, const FakeClock &clock) {
    const LimitDecision decision = bucket.peek(clock.now());
    if (decision.allowed) {
        bucket.consume();
    }
    return decision.allowed;
}

TEST(TokenBucketTest, StartsFullAndAllowsBurst) {
    FakeClock clock;
    TokenBucket bucket({.rate = 1.0, .burst = 3}, clock.now());

    EXPECT_TRUE(take(bucket, clock));
    EXPECT_TRUE(take(bucket, clock));
    EXPECT_TRUE(take(bucket, clock));
    EXPECT_FALSE(take(bucket, clock));
}

TEST(TokenBucketTest, ReportsRemainingAfterThisRequest) {
    FakeClock clock;
    TokenBucket bucket({.rate = 1.0, .burst = 3}, clock.now());

    EXPECT_EQ(bucket.peek(clock.now()).remaining, 2);
    bucket.consume();
    EXPECT_EQ(bucket.peek(clock.now()).remaining, 1);
}

TEST(TokenBucketTest, PeekDoesNotSpend) {
    FakeClock clock;
    TokenBucket bucket({.rate = 1.0, .burst = 1}, clock.now());

    EXPECT_TRUE(bucket.peek(clock.now()).allowed);
    EXPECT_TRUE(bucket.peek(clock.now()).allowed);
}

TEST(TokenBucketTest, RefillsWithTime) {
    FakeClock clock;
    TokenBucket bucket({.rate = 2.0, .burst = 1}, clock.now());
    ASSERT_TRUE(take(bucket, clock));
    ASSERT_FALSE(take(bucket, clock));

    clock.advance(milliseconds(499)); // 2 tokens/s -> one token every 500 ms
    EXPECT_FALSE(take(bucket, clock));

    clock.advance(milliseconds(1));
    EXPECT_TRUE(take(bucket, clock));
}

TEST(TokenBucketTest, NeverHoldsMoreThanBurst) {
    FakeClock clock;
    TokenBucket bucket({.rate = 10.0, .burst = 2}, clock.now());

    clock.advance(milliseconds(60000)); // a minute of silence

    EXPECT_TRUE(take(bucket, clock));
    EXPECT_TRUE(take(bucket, clock));
    EXPECT_FALSE(take(bucket, clock));
}

TEST(TokenBucketTest, TellsWhenToRetry) {
    FakeClock clock;
    TokenBucket bucket({.rate = 0.5, .burst = 1}, clock.now()); // one request per 2 s
    ASSERT_TRUE(take(bucket, clock));

    EXPECT_EQ(bucket.peek(clock.now()).retry_after, milliseconds(2000));

    clock.advance(milliseconds(1500));
    EXPECT_EQ(bucket.peek(clock.now()).retry_after, milliseconds(500));
}

} // namespace

} // namespace gateway::core