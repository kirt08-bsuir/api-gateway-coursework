#include "net/connection_pool.hpp"

#include <array>
#include <boost/asio/buffer.hpp>
#include <boost/asio/error.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core/error.hpp>
#include <utility>

namespace gateway::net {

namespace asio = boost::asio;
namespace beast = boost::beast;
using tcp = asio::ip::tcp;

namespace {

bool is_alive(tcp::socket &socket) {
    beast::error_code ec;
    socket.non_blocking(true, ec);
    if (ec) {
        return false;
    }

    // tcp::socket::message_peek = only see what inside, do not take anything from socket
    // we create buffer because of system call interface that beast has under the hood
    std::array<char, 1> byte{};
    socket.receive(asio::buffer(byte), tcp::socket::message_peek, ec);
    return ec == asio::error::would_block;
}

} // namespace

std::optional<beast::tcp_stream> ConnectionPool::take(const std::string &address) {
    std::deque<IdleConnection> &connections = idle_[address];
    const auto now = std::chrono::steady_clock::now();

    // close all connection that waits too long (already dead)
    while (!connections.empty() && now - connections.front().idle_since >= idle_timeout_) {
        connections.pop_front();
    }

    // the newest one is the most likely to be alive
    while (!connections.empty()) {
        beast::tcp_stream stream = std::move(connections.back().stream);
        connections.pop_back();

        if (is_alive(stream.socket())) {
            return stream;
        }

        // dead: the destructor closes the socket, try the next one
    }

    return std::nullopt;
}

void ConnectionPool::put(const std::string &address, beast::tcp_stream stream) {
    if (idle_timeout_ == std::chrono::milliseconds::zero()) {
        return; // the pool is turned off
    }

    stream.expires_never();
    idle_[address].push_back({
        .stream = std::move(stream),
        .idle_since = std::chrono::steady_clock::now(),
    });
}

} // namespace gateway::net