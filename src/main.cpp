#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/address.hpp>
#include <boost/asio/signal_set.hpp>
#include <boost/system/error_code.hpp>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fmt/core.h>
#include <optional>
#include <spdlog/spdlog.h>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "config/yaml_loader.hpp"
#include "core/address.hpp"
#include "core/clock.hpp"
#include "core/config.hpp"
#include "core/config_validator.hpp"
#include "core/load_balancing/algorithm_factory.hpp"
#include "core/load_balancing/upstream_selector.hpp"
#include "core/metrics.hpp"
#include "core/rate_limiting/algorithm_factory.hpp"
#include "core/rate_limiting/rate_limiter.hpp"
#include "core/router.hpp"
#include "net/access_log.hpp"
#include "net/http_server.hpp"
#include "net/monitoring_server.hpp"
#include "net/upstream_client.hpp"

namespace asio = boost::asio;
using tcp = asio::ip::tcp;

namespace {

std::optional<tcp::endpoint> make_endpoint(
    const gateway::core::HostPort &listen,
    std::string_view key
) {
    boost::system::error_code ec;
    const asio::ip::address address = asio::ip::make_address(listen.host, ec);

    if (ec) {
        fmt::print(stderr, "config {}: \"{}\" is not an IP address\n", key, listen.host);
        return std::nullopt;
    }

    return tcp::endpoint{address, listen.port};
}

} // namespace

int main(int argc, char *argv[]) {
    const std::string config_path = argc > 1 ? argv[1] : "gateway.yaml";

    gateway::net::init_logging();

    gateway::core::Config config;
    try {
        config = gateway::config::load_config_file(config_path);
    } catch (const gateway::config::ConfigError &e) {
        fmt::print(stderr, "config {}: {}\n", config_path, e.what());
        return EXIT_FAILURE;
    }

    if (const std::vector<std::string> errors = gateway::core::validate_config(config);
        !errors.empty()) {
        fmt::print(stderr, "config {} is invalid:\n", config_path);
        for (const std::string &error : errors) {
            fmt::print(stderr, " - {}\n", error);
        }
        return EXIT_FAILURE;
    }

    const std::optional<tcp::endpoint> listen_endpoint =
        make_endpoint(config.server.listen, "server.listen");
    const std::optional<tcp::endpoint> monitoring_endpoint =
        make_endpoint(config.monitoring.listen, "monitoring.listen");

    if (!listen_endpoint || !monitoring_endpoint) {
        return EXIT_FAILURE;
    }

    asio::io_context ioc; // event loop

    const gateway::core::Router router(std::move(config.routes));
    gateway::net::UpstreamClient upstream_client(config.upstream_pool.idle_timeout);

    const gateway::core::SystemClock clock;

    gateway::core::RateLimiter rate_limiter(
        gateway::core::find_rate_limit_algorithm(config.rate_limiting.algorithm),
        clock
    );

    gateway::core::UpstreamSelector upstream_selector(
        gateway::core::find_load_balancer(config.load_balancing.algorithm)
    );

    gateway::core::Metrics metrics;

    gateway::net::HttpServer server(
        ioc,
        *listen_endpoint,
        config.server,
        upstream_client,
        router,
        rate_limiter,
        upstream_selector,
        config.rate_limiting.api_key_header,
        metrics
    );
    server.start();

    gateway::net::MonitoringServer monitoring_server(ioc, *monitoring_endpoint, metrics, server);
    monitoring_server.start();

    asio::signal_set signals(ioc, SIGINT, SIGTERM);
    signals.async_wait([&ioc](const boost::system::error_code &, int sig) {
        spdlog::info("signal {}, stopping", sig);
        ioc.stop();
    });

    ioc.run();
    return EXIT_SUCCESS;
}