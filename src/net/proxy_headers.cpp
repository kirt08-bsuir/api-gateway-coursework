#include "net/proxy_headers.hpp"

#include <boost/beast/http/field.hpp>
#include <boost/beast/http/fields.hpp>
#include <boost/uuid/random_generator.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "core/headers.hpp"

namespace gateway::net {

namespace http = boost::beast::http;

namespace {

constexpr std::string_view request_id_header = "X-Request-Id";

void remove_hop_by_hop(http::fields &fields) {
    const std::vector<std::string> names =
        core::hop_by_hop_headers(fields[http::field::connection]);

    for (const std::string &name : names) {
        fields.erase(name);
    }
}

} // namespace

std::string take_request_id(const HttpRequest &request) {
    const std::string_view incoming = request[request_id_header];

    if (core::is_valid_request_id(incoming)) {
        return std::string(incoming);
    }

    thread_local boost::uuids::random_generator generator;
    return boost::uuids::to_string(generator());
}

void prepare_upstream_request(
    HttpRequest &request,
    std::string_view client_ip,
    std::string_view request_id
) {
    const std::string original_host(request[http::field::host]);

    remove_hop_by_hop(request);

    // Remove Expect: 100-continue because the gateway already read the body
    // Otherwise, the upstream might send a 100 Continue instead of the final response
    request.erase(http::field::expect);

    request.set(http::field::x_forwarded_for, client_ip);
    request.set(http::field::x_forwarded_proto, "http");

    if (original_host.empty()) {
        request.erase(http::field::x_forwarded_host);
    } else {
        request.set(http::field::x_forwarded_host, original_host);
    }

    request.set(request_id_header, request_id);
}

void prepare_client_response(
    HttpResponse &response,
    bool head_request,
    std::string_view strip_prefix,
    const core::Upstream &upstream
) {
    remove_hop_by_hop(response);

    response.erase(http::field::server);

    const auto location = response.find(http::field::location);
    if (location != response.end()) {
        response.set(
            http::field::location,
            core::rewrite_location(location->value(), strip_prefix, upstream)
        );
    }

    const bool without_body = head_request || response.result() == http::status::no_content ||
                              response.result() == http::status::not_modified;

    if (!without_body && response.find(http::field::content_length) == response.end()) {
        response.prepare_payload();
    }
}

} // namespace gateway::net