#include "net/access_log.hpp"

#include <chrono>
#include <ctime>
#include <fmt/chrono.h>
#include <fmt/format.h>
#include <memory>
#include <nlohmann/json.hpp>
#include <spdlog/cfg/env.h>
#include <spdlog/pattern_formatter.h>
#include <spdlog/sinks/stdout_sinks.h>
#include <spdlog/spdlog.h>
#include <string>
#include <utility>

namespace gateway::net {

namespace {

using Json = nlohmann::ordered_json;

// replace: a client may send broken UTF-8, by default dump() throws on it
std::string to_line(const Json &json) {
    return json.dump(-1, ' ', false, Json::error_handler_t::replace);
}

class JsonMessageFlag : public spdlog::custom_flag_formatter {
public:
    void format(const spdlog::details::log_msg &msg, const std::tm &, spdlog::memory_buf_t &dest)
        override {
        const std::string text = to_line(std::string(msg.payload.data(), msg.payload.size()));
        dest.append(text.data(), text.data() + text.size());
    }

    std::unique_ptr<spdlog::custom_flag_formatter> clone() const override {
        return std::make_unique<JsonMessageFlag>();
    }
};

std::shared_ptr<spdlog::logger> make_access_logger() {
    auto logger = spdlog::stdout_logger_mt("access");
    logger->set_pattern("%v");
    return logger;
}

double to_ms(std::chrono::steady_clock::duration duration) {
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(duration);
    return static_cast<double>(us.count()) / 1000.0;
}

} // namespace

void init_logging() {
    auto formatter = std::make_unique<spdlog::pattern_formatter>(spdlog::pattern_time_type::utc);
    formatter->add_flag<JsonMessageFlag>('*');
    formatter->set_pattern(
        R"({"time":"%Y-%m-%dT%H:%M:%S.%eZ","log_type":"app","level":"%l","message":%*})"
    );

    auto logger = spdlog::stderr_logger_mt("app");
    logger->set_formatter(std::move(formatter));

    spdlog::set_default_logger(logger);
    spdlog::cfg::load_env_levels();
}

void write_access_log(const AccessRecord &record) {
    // create once, on the first call
    static const std::shared_ptr<spdlog::logger> logger = make_access_logger();

    if (!logger->should_log(spdlog::level::info)) {
        return;
    }

    const auto now =
        std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());

    Json line = {
        {"time", fmt::format("{:%FT%T}Z", now)},
        {"log_type", "access"},
        {"request_id", record.request_id},
        {"client", record.client},
        {"method", record.method},
        {"path", record.path},
        {"route", record.route},
        {"status", record.status},
        {"duration_ms", to_ms(record.duration)},
    };

    if (!record.upstream.empty()) {
        line["upstream"] = record.upstream;
        line["upstream_ms"] = to_ms(record.upstream_duration);
    }

    logger->info(to_line(line));
}

} // namespace gateway::net