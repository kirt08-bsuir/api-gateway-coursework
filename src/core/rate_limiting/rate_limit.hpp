#pragma once

#include <cstddef>

namespace gateway::core {

enum class RateLimitKey {
    ClientIp,
    ApiKey,
    Global,
};

struct RateLimitParams {
    double rate = 1.0;     // request per second on average
    std::size_t burst = 1; // how many requests may maximum pass at once
};

struct RateLimit {
    // initialization to avoid garbage inside this field;
    // the real information will be put based on YAML config
    RateLimitKey key = RateLimitKey::ClientIp;

    RateLimitParams params{};
};

} // namespace gateway::core