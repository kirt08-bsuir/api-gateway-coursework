#pragma once

#include <boost/asio/awaitable.hpp>
#include <boost/beast/core/error.hpp>
#include <boost/beast/http/message.hpp>
#include <boost/beast/http/string_body.hpp>
#include <boost/system/error_code.hpp>
#include <boost/system/system_error.hpp>
#include <chrono>

#include "core/upstream.hpp"
#include "net/connection_pool.hpp"

namespace gateway::net {

using HttpRequest = boost::beast::http::request<boost::beast::http::string_body>;
using HttpResponse = boost::beast::http::response<boost::beast::http::string_body>;

enum class UpstreamStage {
    Connect,  // DNS or TCP connect: the request was NOT sent, upstream did nothing
    Exchange, // sending the request or reading the response: upstream MAY have processed it
};

class UpstreamError : public boost::system::system_error {
public:
    UpstreamError(UpstreamStage stage, const boost::system::error_code &ec)
        : boost::system::system_error(ec), stage_(stage){};

    UpstreamStage stage() const noexcept { return stage_; }

    bool timed_out() const noexcept { return code() == boost::beast::error::timeout; }

private:
    UpstreamStage stage_;
};

class UpstreamClient {
public:
    explicit UpstreamClient(std::chrono::milliseconds pool_idle_timeout);

    /**
     * @brief Forwards HTTP request to specified upstream server and returns its response
     * @param upstream Target backend service (host and port)
     * @param timeouts How long to wait for connect and for the response
     * @param request Incoming request (client -> gateway)
     * @return Awaitable resolving (result) to the HTTP response received from the upstream (backend
     *service)
     * @throws UpstreamError with the failed stage and error code
     */
    boost::asio::awaitable<HttpResponse> forward(
        const core::Upstream &upstream,
        const core::UpstreamTimeouts &timeouts,
        HttpRequest &request
    );

private:
    ConnectionPool pool_;
};

} // namespace gateway::net