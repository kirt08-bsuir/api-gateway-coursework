#include "net/monitoring_server.hpp"

#include <atomic>
#include <boost/asio/as_tuple.hpp>
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/detached.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <chrono>
#include <cstddef>
#include <spdlog/spdlog.h>
#include <utility>

namespace gateway::net {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
using tcp = asio::ip::tcp;

namespace {

constexpr auto use_tuple = asio::as_tuple(asio::use_awaitable);

constexpr std::chrono::seconds timeout{5};

} // namespace

MonitoringServer::MonitoringServer(
    asio::io_context &ioc,
    const tcp::endpoint &endpoint,
    const core::Metrics &metrics,
    const std::atomic<std::size_t> &active_connections
)
    : acceptor_(ioc, endpoint), metrics_(metrics), active_connections_(active_connections) {}

void MonitoringServer::start() {
    spdlog::info(
        "monitoring on {}:{}",
        acceptor_.local_endpoint().address().to_string(),
        acceptor_.local_endpoint().port()
    );

    // asio::detached -> fire and forgot
    asio::co_spawn(acceptor_.get_executor(), accept_loop(), asio::detached);
}

asio::awaitable<void> MonitoringServer::accept_loop() {
    for (;;) {
        auto [ec, socket] = co_await acceptor_.async_accept(use_tuple);

        if (ec == asio::error::operation_aborted) {
            co_return;
        }
        if (ec) {
            spdlog::error("monitoring accept error: {}", ec.message());
            continue;
        }

        asio::co_spawn(
            acceptor_.get_executor(),
            handle(beast::tcp_stream(std::move(socket))),
            asio::detached
        );
    }
}

asio::awaitable<void> MonitoringServer::handle(beast::tcp_stream stream) {
    beast::flat_buffer buffer;
    http::request<http::string_body> req;

    stream.expires_after(timeout);
    auto [read_ec, read_bytes] = co_await http::async_read(stream, buffer, req, use_tuple);
    if (read_ec) {
        co_return;
    }

    http::response<http::string_body> res{http::status::ok, req.version()};
    res.set(http::field::content_type, "text/plain; version=0.0.4; charset=utf-8");

    if (req.target() == "/health") {
        res.body() = "ok\n";
    } else if (req.target() == "/metrics") {
        res.body() = metrics_.render(active_connections_);
    } else {
        res.result(http::status::not_found);
        res.body() = "404 Not Found\n";
    }

    res.keep_alive(false);
    res.prepare_payload();

    stream.expires_after(timeout);
    co_await http::async_write(stream, res, use_tuple);

    beast::error_code ignored;
    stream.socket().shutdown(tcp::socket::shutdown_send, ignored);
}

} // namespace gateway::net