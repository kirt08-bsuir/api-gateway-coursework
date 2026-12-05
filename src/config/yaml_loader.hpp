#pragma once

#include <stdexcept>
#include <string>

#include "core/config.hpp"

namespace gateway::config {

class ConfigError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/**
 * @brief Reads a YAML configuration file and parses it into a core::Config object.
 * @param path Path to the configuration file.
 * @throws ConfigError If the file cannot be opened, contains invalid YAML,
 *         or has missing/invalid keys or types.
 */
core::Config load_config_file(const std::string &path);

} // namespace gateway::config