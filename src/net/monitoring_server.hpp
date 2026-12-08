#pragma once

#include <boost/asio/awaitable.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core/tcp_stream.hpp>

#include "core/metrics.hpp"
#include "net/http_server.hpp"

namespace gateway::net {

class MonitoringServer {
public:
    MonitoringServer(
        boost::asio::io_context &ioc,
        const boost::asio::ip::tcp::endpoint &endpoint,
        const core::Metrics &metrics,
        const HttpServer &http_server
    );

    void start();

private:
    boost::asio::awaitable<void> accept_loop();
    boost::asio::awaitable<void> handle(boost::beast::tcp_stream stream);

    boost::asio::ip::tcp::acceptor acceptor_;
    const core::Metrics &metrics_;
    const HttpServer &http_server_;
};

} // namespace gateway::net