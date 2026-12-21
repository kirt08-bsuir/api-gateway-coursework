#pragma once

#include <string>
#include <vector>

#include "core/config.hpp"

namespace gateway::core {

/*
 / if Config doesn't include any mistakes the result will be an empty vector
 / otherwise it will contain all mistakes
*/
std::vector<std::string> validate_config(const Config &config);

} // namespace gateway::core