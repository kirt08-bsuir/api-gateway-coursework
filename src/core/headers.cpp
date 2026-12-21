#include "core/headers.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace gateway::core {

namespace {

/// @brief Standard HTTP hop-by-hop headers (lowercase) that must not be forwarded.
constexpr std::array<std::string_view, 8> standard_hop_by_hop{
    "connection",          // Connection management (keep-alive / close)
    "keep-alive",          // Keep-alive parameters (e.g., timeout=5)
    "proxy-authenticate",  // Proxy authentication (not used; gateway has no auth)
    "proxy-authorization", // Proxy authorization credentials
    "te",                  // Transfer encodings accepted by the client
    "trailer",             // Headers sent after a chunked body
    "transfer-encoding",   // Chunked encoding (body is already fully assembled)
    "upgrade",             // Protocol upgrade (e.g., WebSocket/HTTP2 — out of scope)
};

constexpr std::size_t max_request_id_length = 128;

std::string_view trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }

    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }

    return text;
}

constexpr char ascii_to_lower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}

std::string to_lower(std::string_view text) {
    std::string result(text);
    std::ranges::transform(result, result.begin(), ascii_to_lower);
    return result;
}

} // namespace

std::vector<std::string> hop_by_hop_headers(std::string_view connection_value) {
    std::vector<std::string> result(standard_hop_by_hop.begin(), standard_hop_by_hop.end());

    while (!connection_value.empty()) {
        const std::size_t comma = connection_value.find(',');
        const std::string_view token = trim(connection_value.substr(0, comma));

        if (!token.empty()) {
            result.push_back(to_lower(token));
        }

        if (comma == std::string::npos) {
            break;
        }

        connection_value.remove_prefix(comma + 1);
    }

    return result;
}

bool is_valid_request_id(std::string_view request_id) {
    if (request_id.empty() || request_id.size() > max_request_id_length) {
        return false;
    }

    return std::ranges::all_of(request_id, [](unsigned char c) {
        return std::isalnum(c) || c == '-' || c == '_' || c == '.';
    });
}

std::string rewrite_location(
    std::string_view location,
    std::string_view strip_prefix,
    const Upstream &upstream
) {
    std::string_view path = location;

    constexpr std::string_view schema = "http://";
    const std::string address = upstream.address();

    // Stage 1: Strip upstream origin to extract the relative path.
    //   "http://127.0.0.1:8080/login"  -> path = "/login"
    //   "http://127.0.0.1:8080"        -> path = "/"
    if (location.starts_with(schema)) {
        const std::string_view without_schema = location.substr(schema.size());

        if (without_schema.starts_with(address)) {
            const std::string_view rest = without_schema.substr(address.size());

            if (rest.empty()) {
                path = "/";
            } else if (rest.front() == '/') {
                path = rest;
            } else {
                return std::string(location);
            }
        }
    }

    // Stage 2: Leave external or protocol-relative URLs untouched.
    //   "https://example.com/page" -> returns "https://example.com/page"
    //   "//cdn.example.com/app.js" -> returns "//cdn.example.com/app.js"
    if (!path.starts_with('/') || path.starts_with("//")) {
        return std::string(location);
    }

    // Stage 3: Prepend strip_prefix to the relative path.
    //   strip_prefix = "/api", path = "/login" -> returns "/api/login"
    //   strip_prefix = "",     path = "/login" -> returns "/login"
    if (strip_prefix.empty()) {
        return std::string(path);
    }

    std::string result;
    result.reserve(strip_prefix.size() + path.size());
    result.append(strip_prefix);
    result.append(path);

    return result;
}

} // namespace gateway::core
