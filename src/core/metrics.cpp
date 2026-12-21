#include "core/metrics.hpp"

#include <format>
#include <mutex>

namespace gateway::core {

namespace {

std::string labels(const std::pair<std::string, unsigned> &key) {
    return std::format("route=\"{}\",status=\"{}\"", key.first, key.second);
}

} // namespace

void Metrics::record(
    const std::string &route,
    unsigned status,
    std::chrono::duration<double> duration
) {
    const double seconds = duration.count();

    const std::lock_guard lock(mutex_);

    Series &series = series_[{route.empty() ? "none" : route, status}];

    series.count++;
    series.total_seconds += seconds;

    for (std::size_t i = 0; i < bounds_.size(); ++i) {
        if (seconds <= bounds_[i]) {
            ++series.buckets[i];
        }
    }
}

std::string Metrics::render(std::size_t active_connections) const {
    const std::lock_guard lock(mutex_);

    std::string out;

    out += "# TYPE gateway_active_connections gauge\n";
    out += std::format("gateway_active_connections {}\n", active_connections);

    out += "# TYPE gateway_requests_total counter\n";
    for (const auto &[key, series] : series_) {
        out += std::format("gateway_requests_total{{{}}} {}\n", labels(key), series.count);
    }

    out += "# TYPE gateway_request_duration_seconds histogram\n";
    for (const auto &[key, series] : series_) {
        const std::string name = "gateway_request_duration_seconds";
        const std::string tags = labels(key);

        for (std::size_t i = 0; i < bounds_.size(); ++i) {
            out += std::format(
                "{}_bucket{{{},le=\"{}\"}} {}\n",
                name,
                tags,
                bounds_[i],
                series.buckets[i]
            );
        }
        out += std::format("{}_bucket{{{},le=\"+Inf\"}} {}\n", name, tags, series.count);
        out += std::format("{}_sum{{{}}} {}\n", name, tags, series.total_seconds);
        out += std::format("{}_count{{{}}} {}\n", name, tags, series.count);
    }

    return out;
}

} // namespace gateway::core