#include "net/upstream_client.hpp"

// tcp::resolver help us to convert domain like google.com into list of IP
// in your case, we can put inside config information like 'fastapi:8000'
// and it will be changed for example into 127.0.0.1:800
#include <boost/asio/ip/tcp.hpp> // tcp::resolver

// asio::this_coro::executor allow us to get event loop inside wich your couritine was started
#include <boost/asio/as_tuple.hpp>
#include <boost/asio/this_coro.hpp> // asio::this_coro::executor
#include <boost/asio/use_awaitable.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <chrono>
#include <optional>
#include <string>
#include <utility>

namespace gateway::net {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;

using tcp = asio::ip::tcp;

namespace {

constexpr auto use_tuple = asio::as_tuple(asio::use_awaitable);

asio::awaitable<beast::tcp_stream> open_connection(
    const core::Upstream &upstream,
    std::chrono::milliseconds timeout
) {
    auto executor = co_await asio::this_coro::executor;

    // here can be additional request to DNS
    tcp::resolver resolver(executor);
    const auto [resolve_ec, endpoints] =
        co_await resolver.async_resolve(upstream.host, std::to_string(upstream.port), use_tuple);

    if (resolve_ec) {
        throw UpstreamError(UpstreamStage::Connect, resolve_ec);
    }

    // create tcp socket
    beast::tcp_stream stream(executor);

    stream.expires_after(timeout);
    auto [connect_ec, connected_to] = co_await stream.async_connect(endpoints, use_tuple);

    if (connect_ec) {
        throw UpstreamError(UpstreamStage::Connect, connect_ec);
    }

    co_return stream;
}

} // namespace

UpstreamClient::UpstreamClient(std::chrono::milliseconds pool_idle_timeout)
    : pool_(pool_idle_timeout) {}

asio::awaitable<HttpResponse> UpstreamClient::forward(
    const core::Upstream &upstream,
    const core::UpstreamTimeouts &timeouts,
    HttpRequest &request
) {
    const std::string address = upstream.address();

    std::optional<beast::tcp_stream> stream = pool_.take(address);
    if (!stream) {
        stream.emplace(co_await open_connection(upstream, timeouts.connect));
    }

    // prepare request for sending
    // change Host into address of our service
    request.set(http::field::host, upstream.address());

    request.keep_alive(true);

    // recalculate Content-Length header
    request.prepare_payload();

    stream->expires_after(timeouts.response);

    auto [write_ec, written] = co_await http::async_write(*stream, request, use_tuple);

    if (write_ec) {
        throw UpstreamError(UpstreamStage::Exchange, write_ec);
    }

    // getting response
    beast::flat_buffer buffer;
    http::response_parser<http::string_body> parser;

    if (request.method() == http::verb::head) {
        parser.skip(true);
    }

    auto [read_ec, read] = co_await http::async_read(*stream, buffer, parser, use_tuple);

    if (read_ec) {
        throw UpstreamError(UpstreamStage::Exchange, read_ec);
    }

    if (parser.keep_alive() && buffer.size() == 0) {
        pool_.put(address, std::move(*stream));
    }

    // release() - get done message from parser
    co_return parser.release();
}

} // namespace gateway::net