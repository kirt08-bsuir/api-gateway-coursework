#pragma once

#include <atomic>
#include <boost/asio/awaitable.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core/tcp_stream.hpp>
#include <cstddef>

#include "core/metrics.hpp"

namespace gateway::net {

class MonitoringServer {
public:
    MonitoringServer(
        boost::asio::io_context &ioc,
        const boost::asio::ip::tcp::endpoint &endpoint,
        const core::Metrics &metrics,
        const std::atomic<std::size_t> &active_connections
    );

    void start();

private:
    boost::asio::awaitable<void> accept_loop();
    boost::asio::awaitable<void> handle(boost::beast::tcp_stream stream);

    boost::asio::ip::tcp::acceptor acceptor_;
    const core::Metrics &metrics_;
    const std::atomic<std::size_t> &active_connections_;
};

} // namespace gateway::net