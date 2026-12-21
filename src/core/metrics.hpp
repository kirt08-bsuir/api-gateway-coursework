#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <utility>

namespace gateway::core {

class Metrics {
public:
    void record(const std::string &route, unsigned status, std::chrono::duration<double> duration);

    std::string render(std::size_t active_connections) const;

private:
    // upper bounds of the histogram buckets, in seconds
    static constexpr std::array<double, 12> bounds_{
        0.001,
        0.0025,
        0.005,
        0.01,
        0.025,
        0.05,
        0.1,
        0.25,
        0.5,
        1,
        2.5,
        5,
    };

    struct Series {
        std::uint64_t count = 0;
        double total_seconds = 0;
        std::array<std::uint64_t, bounds_.size()> buckets{};
    };

    // mutable allow to change mutex inside const method
    mutable std::mutex mutex_;

    // key: <route, status>
    // value: <count, total_seconds, buckets[...]>
    std::map<std::pair<std::string, unsigned>, Series> series_;
};

} // namespace gateway::core