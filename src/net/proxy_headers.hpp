#pragma once

#include <string>
#include <string_view>

#include "core/upstream.hpp"
#include "net/upstream_client.hpp"

namespace gateway::net {

std::string take_request_id(const HttpRequest &request);

// client -> gateway -> upstream -> gateway -> client
// working on 2 stage (gateway -> upstream)
// should be called before `forward`
void prepare_upstream_request(
    HttpRequest &request,
    std::string_view client_ip,
    std::string_view request_id
);

// client -> gateway -> upstream -> gateway -> client
// working on 4 stage (gateway -> client)
/// @param head_request True if the original client request used the HEAD method.
void prepare_client_response(
    HttpResponse &response,
    bool head_request,
    std::string_view strip_prefix,
    const core::Upstream &upstream
);

} // namespace gateway::net