#include "core/rate_limiting/algorithm_factory.hpp"

#include <array>
#include <memory>

#include "core/rate_limiting/algorithms/token_bucket.hpp"

namespace gateway::core {

namespace {

template <typename Algorithm>
std::unique_ptr<RateLimitAlgorithm> create(const RateLimitParams &params, Clock::time_point now) {
    return std::make_unique<Algorithm>(params, now);
}

struct AlgorithmEntry {
    std::string_view name; // value of `rate_limiting.algorithm` in YAML
    RateLimitAlgorithmFactory factory;
};

constexpr std::array algorithms{
    AlgorithmEntry{"token_bucket", create<TokenBucket>},
};

} // namespace

RateLimitAlgorithmFactory find_rate_limit_algorithm(std::string_view name) {
    for (const AlgorithmEntry &entry : algorithms) {
        if (entry.name == name) {
            return entry.factory;
        }
    }
    return nullptr;
}

std::string rate_limit_algorithm_names() {
    std::string result;
    for (const AlgorithmEntry &entry : algorithms) {
        if (!result.empty()) {
            result += ", ";
        }
        result += entry.name;
    }
    return result;
}

} // namespace gateway::core