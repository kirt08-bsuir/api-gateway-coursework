#pragma once

#include <boost/beast/core/tcp_stream.hpp>
#include <chrono>
#include <deque>
#include <optional>
#include <string>
#include <unordered_map>

namespace gateway::net {

class ConnectionPool {
public:
    explicit ConnectionPool(std::chrono::milliseconds idle_timeout) : idle_timeout_(idle_timeout) {}

    // nullopt: there is no live connection to this address, open a new one
    std::optional<boost::beast::tcp_stream> take(const std::string &address);

    void put(const std::string &address, boost::beast::tcp_stream stream);

private:
    struct IdleConnection {
        boost::beast::tcp_stream stream;
        std::chrono::steady_clock::time_point idle_since;
    };

    std::chrono::milliseconds idle_timeout_;

    // by "host:port"; front - the oldest connection, back - the newest
    std::unordered_map<std::string, std::deque<IdleConnection>> idle_;
};

} // namespace gateway::net