#include "core/address.hpp"

#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace gateway::core {

std::optional<HostPort> parse_host_port(std::string_view text) {
    const std::size_t colon = text.rfind(':');

    if (colon == std::string_view::npos || colon == 0) {
        return std::nullopt;
    }

    std::string_view host = text.substr(0, colon);
    std::string_view port_text = text.substr(colon + 1);

    unsigned port = 0;
    const char *first = port_text.data();
    const char *last = port_text.data() + port_text.size();
    const auto [end, ec] = std::from_chars(first, last, port);

    // ec != errc{}  -> not a number ("abc", "")
    // end != last   -> number, but after it something bad ("80x", "90abc")
    // 0 and > 65535 -> there isn't such TCP port
    if (ec != std::errc{} || end != last || port == 0 || port > 65535) {
        return std::nullopt;
    }

    return HostPort{.host = std::string(host), .port = static_cast<std::uint16_t>(port)};
}

std::optional<Upstream> parse_upstream_url(std::string_view url) {
    constexpr std::string_view schema = "http://";
    if (!url.starts_with(schema)) {
        return std::nullopt;
    }
    url.remove_prefix(schema.size());

    if (url.ends_with('/')) {
        url.remove_suffix(1);
    }

    if (url.find('/') != std::string_view::npos) {
        return std::nullopt;
    }

    const std::optional<HostPort> host_port = parse_host_port(url);
    if (!host_port) {
        return std::nullopt;
    }

    return Upstream{.host = host_port->host, .port = host_port->port};
}

} // namespace gateway::core