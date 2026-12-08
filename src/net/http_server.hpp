#pragma once

#include <atomic>
#include <boost/asio/awaitable.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <cstddef>

#include "core/config.hpp"
#include "core/load_balancing/upstream_selector.hpp"
#include "core/metrics.hpp"
#include "core/rate_limiting/rate_limiter.hpp"
#include "core/router.hpp"
#include "net/upstream_client.hpp"

namespace gateway::net {

class HttpServer {
public:
    HttpServer(
        boost::asio::io_context &ioc,
        const boost::asio::ip::tcp::endpoint &endpoint,
        const core::ServerConfig &settings,
        UpstreamClient &upstream_client,
        const core::Router &router,
        core::RateLimiter &rate_limiter,
        core::UpstreamSelector &upstream_selector,
        std::string api_key_header,
        core::Metrics &metrics,
        std::atomic<std::size_t> &active_connections
    );

    void start();

private:
    boost::asio::awaitable<void> accept_loop();

    boost::asio::ip::tcp::acceptor acceptor_;

    const core::ServerConfig settings_;
    std::atomic<std::size_t> &active_connections_;

    UpstreamClient &upstream_client_;

    const core::Router &router_;

    core::RateLimiter &rate_limiter_;
    core::UpstreamSelector &upstream_selector_;
    const std::string api_key_header_;

    core::Metrics &metrics_;
};

} // namespace gateway::net