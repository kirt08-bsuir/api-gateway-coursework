#pragma once

#include <chrono>
#include <cstdint>
#include <string>

namespace gateway::core {

// struct with information how to connect to upstream
struct Upstream {
    std::string host;
    std::uint16_t port = 80;

    std::string address() const { return host + ":" + std::to_string(port); }
};

struct UpstreamTimeouts {
    std::chrono::milliseconds connect{2000};   // TCP connect(3-way handshake)
    std::chrono::milliseconds response{30000}; // send the request + read the whole response
};

} // namespace gateway::core