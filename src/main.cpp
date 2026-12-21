#include <atomic>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/address.hpp>
#include <boost/asio/signal_set.hpp>
#include <boost/system/error_code.hpp>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fmt/core.h>
#include <memory>
#include <optional>
#include <spdlog/spdlog.h>
#include <string>
#include <string_view>
#include <thread>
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

// one event loop = one thread, with its own acceptor and connection pool
struct Worker {
    asio::io_context ioc{1};
    gateway::net::UpstreamClient upstream_client;
    gateway::net::HttpServer server;

    Worker(
        const gateway::core::Config &config,
        const tcp::endpoint &endpoint,
        const gateway::core::Router &router,
        gateway::core::RateLimiter &rate_limiter,
        gateway::core::UpstreamSelector &upstream_selector,
        gateway::core::Metrics &metrics,
        std::atomic<std::size_t> &active_connections
    )
        : upstream_client(config.upstream_pool.idle_timeout),
          server(
              ioc,
              endpoint,
              config.server,
              upstream_client,
              router,
              rate_limiter,
              upstream_selector,
              config.rate_limiting.api_key_header,
              metrics,
              active_connections
          ) {}
};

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

    const gateway::core::Router router(std::move(config.routes));
    const gateway::core::SystemClock clock;

    gateway::core::RateLimiter rate_limiter(
        gateway::core::find_rate_limit_algorithm(config.rate_limiting.algorithm),
        clock
    );

    gateway::core::UpstreamSelector upstream_selector(
        gateway::core::find_load_balancer(config.load_balancing.algorithm)
    );

    gateway::core::Metrics metrics;

    std::atomic<std::size_t> active_connections = 0;

    std::vector<std::unique_ptr<Worker>> workers;
    for (std::size_t i = 0; i < config.server.threads; ++i) {
        workers.push_back(std::make_unique<Worker>(
            config,
            *listen_endpoint,
            router,
            rate_limiter,
            upstream_selector,
            metrics,
            active_connections
        ));
        workers.back()->server.start();
    }

    asio::io_context &main_ioc = workers.front()->ioc;

    gateway::net::MonitoringServer
        monitoring_server(main_ioc, *monitoring_endpoint, metrics, active_connections);
    monitoring_server.start();

    asio::signal_set signals(main_ioc, SIGINT, SIGTERM);
    signals.async_wait([&workers](const boost::system::error_code &, int sig) {
        spdlog::info("signal {}, stopping", sig);
        for (const auto &worker : workers) {
            worker->ioc.stop();
        }
    });

    std::vector<std::jthread> threads;
    for (std::size_t i = 1; i < workers.size(); ++i) {
        threads.emplace_back([&worker = *workers[i]] { worker.ioc.run(); });
    }
    main_ioc.run();
    threads.clear();

    return EXIT_SUCCESS;
}