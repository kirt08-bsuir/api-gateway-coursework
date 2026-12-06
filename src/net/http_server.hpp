#pragma once

#include <boost/asio/awaitable.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <cstddef>

#include "core/config.hpp"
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
        const core::Router &router
    );

    void start();

private:
    boost::asio::awaitable<void> accept_loop();

    boost::asio::ip::tcp::acceptor acceptor_;

    const core::ServerConfig settings_;
    std::size_t active_connections_ = 0;

    UpstreamClient &upstream_client_;

    const core::Router &router_;
};

} // namespace gateway::net