#include <gtest/gtest.h>

#include <chrono>
#include <string>

#include "core/metrics.hpp"

namespace gateway::core {

namespace {

using std::chrono::milliseconds;

bool has_line(const std::string &text, const std::string &line) {
    return text.find(line + "\n") != std::string::npos;
}

TEST(MetricsTest, CountsRequestsByRouteAndStatus) {
    Metrics metrics;
    metrics.record("users", 200, milliseconds(1));
    metrics.record("users", 200, milliseconds(1));
    metrics.record("users", 429, milliseconds(1));

    const std::string text = metrics.render(7);

    EXPECT_TRUE(has_line(text, R"(gateway_requests_total{route="users",status="200"} 2)"));
    EXPECT_TRUE(has_line(text, R"(gateway_requests_total{route="users",status="429"} 1)"));
    EXPECT_TRUE(has_line(text, "gateway_active_connections 7"));
}

TEST(MetricsTest, BucketsAreCumulative) {
    Metrics metrics;
    metrics.record("users", 200, milliseconds(3));
    metrics.record("users", 200, milliseconds(30000)); // bigger than any bucket

    const std::string text = metrics.render(0);
    const std::string bucket =
        R"(gateway_request_duration_seconds_bucket{route="users",status="200",le=)";

    EXPECT_TRUE(has_line(text, bucket + R"("0.0025"} 0)"));
    EXPECT_TRUE(has_line(text, bucket + R"("0.005"} 1)"));
    EXPECT_TRUE(has_line(text, bucket + R"("5"} 1)"));
    EXPECT_TRUE(has_line(text, bucket + R"("+Inf"} 2)"));
}

TEST(MetricsTest, UsesNoneWhenThereIsNoRoute) {
    Metrics metrics;
    metrics.record("", 404, milliseconds(1));

    EXPECT_TRUE(
        has_line(metrics.render(0), R"(gateway_requests_total{route="none",status="404"} 1)")
    );
}

} // namespace

} // namespace gateway::core