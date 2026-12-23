#pragma once

#include "core/types.hpp"
#include <string>

namespace pm {

bool load_config(const std::string& path, AppConfig& cfg);
bool save_config(const std::string& path, const AppConfig& cfg);

} // namespace pm
