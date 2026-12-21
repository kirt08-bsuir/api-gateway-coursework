#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/upstream.hpp"

namespace gateway::core {

struct HostPort {
    std::string host;
    std::uint16_t port = 0;
};

/**
 * @brief Parses "host:port" string into host name and port number.
 *
 * @param text Input string (examples: "localhost:8080" or "127.0.0.1:443").
 * @return HostPort on success, or std::nullopt if the format is invalid
 *         or the port is not in the range [1..65535].
 */
std::optional<HostPort> parse_host_port(std::string_view text);

/**
 * @brief Parses HTTP upstream URL into host name and port number.
 *
 * @param url Input URL without path (examples: "http://localhost:8080/" or
 * "http://127.0.0.1:9000").
 * @return Upstream on success, or std::nullopt if the URL is invalid.
 */
std::optional<Upstream> parse_upstream_url(std::string_view url);

} // namespace gateway::core