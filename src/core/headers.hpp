#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "core/upstream.hpp"

namespace gateway::core {

/**
 * @brief Returns lowercase header names that must not be forwarded.
 *
 * Includes standard hop-by-hop headers plus any headers listed in the Connection header.
 *
 * @param connection_value Value of the Connection header (empty if absent).
 * @return List of lowercase header names to exclude from forwarding.
 */
std::vector<std::string> hop_by_hop_headers(std::string_view connection_value);

/**
 * @param text request_id the value from request (client -> gateway)
 */
bool is_valid_request_id(std::string_view request_id);

std::string rewrite_location(
    std::string_view location,
    std::string_view strip_prefix,
    const Upstream &upstream
);

} // namespace gateway::core