#include "net/http_server.hpp"

#include <atomic>
#include <boost/asio/as_tuple.hpp>
#include <boost/asio/awaitable.hpp>
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fmt/format.h>
#include <fmt/ranges.h>
#include <optional>
#include <spdlog/spdlog.h>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <utility>
#include <vector>

#include "core/config.hpp"
#include "core/load_balancing/upstream_selector.hpp"
#include "core/metrics.hpp"
#include "core/rate_limiting/rate_limiter.hpp"
#include "core/router.hpp"
#include "net/access_log.hpp"
#include "net/proxy_headers.hpp"
#include "net/upstream_client.hpp"

namespace gateway::net {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
using tcp = asio::ip::tcp;

namespace {

using Request = http::request<http::string_body>;
using Response = http::response<http::string_body>;

using RequestParser = http::request_parser<http::string_body>;

constexpr auto use_tuple = asio::as_tuple(asio::use_awaitable);

constexpr std::size_t first_read_size = 4096;

class ConnectionSlot {
public:
    explicit ConnectionSlot(std::atomic<std::size_t> &active) : active_(&active) { ++*active_; }

    ConnectionSlot(ConnectionSlot &&other) noexcept
        : active_(std::exchange(other.active_, nullptr)) {}

    ConnectionSlot(const ConnectionSlot &) = delete;
    ConnectionSlot &operator=(const ConnectionSlot &) = delete;
    ConnectionSlot &operator=(ConnectionSlot &&) = delete;

    ~ConnectionSlot() {
        if (active_ != nullptr) {
            --*active_;
        }
    }

private:
    std::atomic<std::size_t> *active_;
};

void log_exception(std::exception_ptr error) {
    if (!error)
        return;
    try {
        std::rethrow_exception(error);
    } catch (const std::exception &e) {
        spdlog::error("coroutine failed: {}", e.what());
    } catch (...) {
        spdlog::error("coroutine failed: unknown exception");
    }
}

Response make_error_response(http::status status, unsigned version, std::string_view text) {
    Response res{status, version};
    res.set(http::field::content_type, "text/plain; charset=utf-8");
    res.body() = std::string(text) + "\n";
    res.prepare_payload();
    return res;
}

/**
 * @brief Transform net request (dependent on Beast) into core request DTO
 * @param request beast::request that you got from client
 * @param client address of original client
 */
core::RequestInfo make_request_info(
    const Request &request,
    const std::string &client,
    const std::string &api_key_header
) {
    const std::string_view target = request.target();
    const std::size_t question_mark_pos = target.find('?');

    return {
        .method = std::string(request.method_string()),
        .path = std::string(target.substr(0, question_mark_pos)),
        .query = question_mark_pos == std::string_view::npos
                     ? ""
                     : std::string(target.substr(question_mark_pos + 1)),
        .client_ip = client,
        .api_key = std::string(request[api_key_header]),
    };
}

Response make_routing_error(const core::RouteResult &route_result, unsigned version) {
    if (route_result.status == core::MatchStatus::NotFound) {
        return make_error_response(http::status::not_found, version, "404 Not Found");
    }

    Response res =
        make_error_response(http::status::method_not_allowed, version, "405 Method Not Allowed");
    res.set(http::field::allow, fmt::format("{}", fmt::join(route_result.route->methods, ", ")));

    return res;
}

Response make_rate_limit_error(const core::RateLimitResult &limit, unsigned version) {
    Response res =
        make_error_response(http::status::too_many_requests, version, "429 Too Many Requests");

    const auto seconds = std::chrono::ceil<std::chrono::seconds>(limit.retry_after);
    res.set(http::field::retry_after, std::to_string(seconds.count()));

    return res;
}

// if connection closed returns `nullopt` else return http status code
std::optional<http::status> status_for_read_error(const beast::error_code &ec) {
    if (ec == http::error::header_limit) {
        return http::status::request_header_fields_too_large; // 431
    }
    if (ec == http::error::body_limit) {
        return http::status::payload_too_large; // 413
    }

    // connection closed
    if (ec == http::error::end_of_stream || ec == http::error::partial_message) {
        return std::nullopt;
    }

    // All HTTP parser errors share the same category, so we check it once
    // instead of listing every single error (bad_method, bad_version, etc.).
    if (ec.category() == http::make_error_code(http::error::bad_method).category()) {
        return http::status::bad_request; // 400
    }

    // socket's errors, connection already closed
    return std::nullopt;
}

void finish_request(AccessRecord &record, core::Metrics &metrics) {
    record.duration = std::chrono::steady_clock::now() - record.started;
    write_access_log(record);
    metrics.record(record.route, record.status, record.duration);
}

// Sends an error response when reading the client request fails.
// `partial` contains only the part of the request we managed to read before the error
// (for example, headers might be parsed, so we can still extract X-Request-Id).
asio::awaitable<void> reject_request(
    beast::tcp_stream &stream,
    const beast::error_code &read_ec,
    const Request &partial,
    AccessRecord &record,
    core::Metrics &metrics,
    const core::ServerConfig &settings
) {
    if (record.request_id.empty()) {
        record.request_id = take_request_id(partial);
    }

    // the stream is already closed by the timer, there is nobody to answer
    if (read_ec == beast::error::timeout) {
        record.status = 408;
        finish_request(record, metrics);
        co_return;
    }

    const std::optional<http::status> status = status_for_read_error(read_ec);
    if (!status) {
        spdlog::debug("[{}] client left: {}", record.client, read_ec.message());
        co_return;
    }

    Response res = make_error_response(
        *status,
        11, // HTTP 1.1
        fmt::format("{} {}", static_cast<unsigned>(*status), http::obsolete_reason(*status))
    );
    res.set("X-Request-Id", record.request_id);
    res.keep_alive(false);

    spdlog::debug("[{}] bad request: {}", record.client, read_ec.message());

    stream.expires_after(settings.write_timeout);
    co_await http::async_write(stream, res, use_tuple);

    record.status = res.result_int();
    finish_request(record, metrics);
}

bool expects_continue(const Request &header) {
    return header.version() >= 11 && beast::iequals(header[http::field::expect], "100-continue");
}

http::status status_for_upstream_error(const UpstreamError &error) {
    if (error.stage() == UpstreamStage::Exchange && error.timed_out()) {
        return http::status::gateway_timeout; // 504
    }

    return http::status::bad_gateway; // 502
}

std::string_view stage_name(UpstreamStage stage) {
    return stage == UpstreamStage::Connect ? "connect" : "exchange";
}

asio::awaitable<Response> proxy_request(
    UpstreamClient &upstream_client,
    core::UpstreamSelector &upstream_selector,
    const core::Route &route,
    std::string upstream_target,
    Request req,
    AccessRecord &record
) {
    const unsigned version = req.version();
    const bool head_request = req.method() == http::verb::head;

    prepare_upstream_request(req, record.client, record.request_id);
    req.target(upstream_target);

    http::status status = http::status::bad_gateway;

    const std::vector<const core::Upstream *> upstreams = upstream_selector.order(route);

    for (std::size_t i = 0; i < upstreams.size(); ++i) {
        const core::Upstream &upstream = *upstreams[i];
        record.upstream = upstream.address();

        try {
            Response res = co_await upstream_client.forward(upstream, route.timeouts, req);

            prepare_client_response(res, head_request, route.strip_prefix, upstream);

            co_return res;
        } catch (const UpstreamError &e) {
            status = status_for_upstream_error(e);

            // Connect: the request was not sent, it is safe to try another upstream.
            // Exchange: upstream may have processed it, a retry could create a second order.
            const bool try_next = e.stage() == UpstreamStage::Connect && i + 1 < upstreams.size();

            spdlog::warn(
                "upstream {} {} error: {} -> {} request_id={}",
                record.upstream,
                stage_name(e.stage()),
                e.code().message(),
                try_next ? "next upstream" : std::to_string(static_cast<unsigned>(status)),
                record.request_id
            );

            if (!try_next) {
                break;
            }
        }
    }

    co_return make_error_response(
        status,
        version,
        fmt::format("{} {}", static_cast<unsigned>(status), http::obsolete_reason(status))
    );
}

asio::awaitable<void> run_session(
    beast::tcp_stream stream,
    [[maybe_unused]] ConnectionSlot slot,
    UpstreamClient &upstream_client,
    const core::Router &router,
    core::RateLimiter &rate_limiter,
    core::UpstreamSelector &upstream_selector,
    const std::string &api_key_header,
    core::Metrics &metrics,
    const core::ServerConfig &settings
) {
    beast::error_code ec;

    const tcp::endpoint peer = stream.socket().remote_endpoint(ec);
    const std::string client = ec ? "unknown" : peer.address().to_string();
    spdlog::debug("[{}] connected", client);

    beast::flat_buffer buffer;

    for (;;) {
        if (buffer.size() == 0) {
            stream.expires_after(settings.idle_timeout);

            auto [idle_ec, recieved] =
                co_await stream.async_read_some(buffer.prepare(first_read_size), use_tuple);

            // client closed the connection or sent nothing for longer than `idle_timeout`
            if (idle_ec) {
                break;
            }

            buffer.commit(recieved);
        }

        AccessRecord record;
        record.client = client;

        RequestParser parser;
        parser.header_limit(static_cast<std::uint32_t>(settings.max_header_bytes));
        parser.body_limit(settings.max_body_bytes);

        stream.expires_after(settings.header_read_timeout);

        auto [header_ec, header_bytes] =
            co_await http::async_read_header(stream, buffer, parser, use_tuple);

        if (header_ec) {
            co_await reject_request(stream, header_ec, parser.get(), record, metrics, settings);
            break;
        }

        const Request &header = parser.get();
        bool keep_alive = header.keep_alive();
        const unsigned version = header.version();

        core::RequestInfo request_info = make_request_info(header, client, api_key_header);

        // make a decision based only on headers
        const core::RouteResult route_result = router.match(request_info);

        record.request_id = take_request_id(header);
        record.method = request_info.method;
        record.path = request_info.path;
        if (route_result.route) {
            record.route = route_result.route->name;
        }

        std::optional<core::RateLimitResult> limit;
        if (route_result.status == core::MatchStatus::Matched) {
            limit = rate_limiter.check(*route_result.route, request_info);
        }

        Response res;

        if (route_result.status != core::MatchStatus::Matched) {
            res = make_routing_error(route_result, version);

            // is_done() == false: the request has a body that we have NOT read yet, it is still in
            // the socket.
            if (!parser.is_done()) {
                keep_alive = false;
            }
        } else if (limit && !limit->allowed) {
            res = make_rate_limit_error(*limit, version);

            // same as above: the unread body is still in the socket
            if (!parser.is_done()) {
                keep_alive = false;
            }
        } else {
            if (expects_continue(header) && !parser.is_done()) {
                http::response<http::empty_body> continue_res{http::status::continue_, version};
                stream.expires_after(settings.write_timeout);
                auto [continue_ec, continue_bytes] =
                    co_await http::async_write(stream, continue_res, use_tuple);
                if (continue_ec) {
                    break;
                }
            }

            stream.expires_after(settings.body_read_timeout);

            auto [body_ec, body_bytes] =
                co_await http::async_read(stream, buffer, parser, use_tuple);
            if (body_ec) {
                co_await reject_request(stream, body_ec, parser.get(), record, metrics, settings);
                break;
            }

            const auto upstream_started = std::chrono::steady_clock::now();

            res = co_await proxy_request(
                upstream_client,
                upstream_selector,
                *route_result.route,
                route_result.upstream_target,
                parser.release(),
                record
            );

            record.upstream_duration = std::chrono::steady_clock::now() - upstream_started;
        }

        if (limit) {
            res.set("X-RateLimit-Limit", std::to_string(limit->limit));
            res.set("X-RateLimit-Remaining", std::to_string(limit->remaining));
        }
        res.set("X-Request-Id", record.request_id);
        res.keep_alive(keep_alive);

        stream.expires_after(settings.write_timeout);

        auto [write_ec, written] = co_await http::async_write(stream, res, use_tuple);

        record.status = res.result_int();
        finish_request(record, metrics);

        if (write_ec) {
            spdlog::debug("[{}] write error: {}", client, write_ec.message());
            break;
        }

        if (!res.keep_alive())
            break;
    }

    stream.socket().shutdown(tcp::socket::shutdown_send, ec);
    spdlog::debug("[{}] disconnected", client);
}

// SO_REUSEPORT: every thread has its own acceptor on the same port
using ReusePort = asio::detail::socket_option::boolean<SOL_SOCKET, SO_REUSEPORT>;

tcp::acceptor make_acceptor(asio::io_context &ioc, const tcp::endpoint &endpoint) {
    tcp::acceptor acceptor(ioc);
    acceptor.open(endpoint.protocol()); // requests a file descriptor from the OS (IPv4 or IPv6)
    acceptor.set_option(tcp::acceptor::reuse_address(true));
    acceptor.set_option(ReusePort(true));
    acceptor.bind(endpoint);
    acceptor.listen();
    return acceptor;
}

} // namespace

HttpServer::HttpServer(
    asio::io_context &ioc,
    const tcp::endpoint &endpoint,
    const core::ServerConfig &settings,
    UpstreamClient &upstream_client,
    const core::Router &router,
    core::RateLimiter &rate_limiter,
    core::UpstreamSelector &upstream_selector,
    std::string api_key_header,
    core::Metrics &metrics,
    std::atomic<std::size_t> &active_connections
)
    : acceptor_(make_acceptor(ioc, endpoint)), settings_(settings),
      active_connections_(active_connections), upstream_client_(upstream_client), router_(router),
      rate_limiter_(rate_limiter), upstream_selector_(upstream_selector),
      api_key_header_(std::move(api_key_header)), metrics_(metrics) {}

void HttpServer::start() {
    spdlog::info(
        "listening on {}:{}",
        acceptor_.local_endpoint().address().to_string(),
        acceptor_.local_endpoint().port()
    );

    asio::co_spawn(acceptor_.get_executor(), accept_loop(), log_exception);
}

asio::awaitable<void> HttpServer::accept_loop() {
    for (;;) {
        auto [ec, socket] = co_await acceptor_.async_accept(use_tuple);

        // operation_aborted - acceptor (has been closed), shutdown server;
        if (ec == asio::error::operation_aborted)
            co_return;
        if (ec) {
            spdlog::error("accept error: {}", ec.message());
            continue;
        }

        if (active_connections_ >= settings_.max_connections) {
            spdlog::warn("connection limit {} reached, closing", settings_.max_connections);
            beast::error_code ignored;
            socket.close(ignored);
            continue;
        }

        // for each connection we create a new coroutine-session
        // beast::tcp_stream wraps a basic socket and adds timeout support.
        asio::co_spawn(
            acceptor_.get_executor(),
            run_session(
                beast::tcp_stream(std::move(socket)),
                ConnectionSlot(active_connections_),
                upstream_client_,
                router_,
                rate_limiter_,
                upstream_selector_,
                api_key_header_,
                metrics_,
                settings_
            ),
            log_exception
        );

        // Do not wait for the session to finish (no co_await); immediately accept the next client.
    }
}

} // namespace gateway::net
