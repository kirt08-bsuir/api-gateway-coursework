#pragma once

#include <chrono>
#include <string>

namespace gateway::net {

struct AccessRecord {
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();

    std::string client;
    std::string request_id;
    std::string method;
    std::string path; // without query params as there can be sensetive information, like token=...
    std::string route;
    std::string upstream; // empty: the gateway answered by itself (404, 429, ...)
    unsigned status = 0;

    std::chrono::steady_clock::duration duration{};
    std::chrono::steady_clock::duration upstream_duration{};
};

void init_logging();

void write_access_log(const AccessRecord &record);

} // namespace gateway::net