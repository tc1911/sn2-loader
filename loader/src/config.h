#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "log.h"

namespace sn2 {

struct LoaderConfig {
    bool console_enabled = true;
    std::string console_key = "~";
    std::string log_level = "info";
    bool safe_mode = false;
    int plugin_load_delay_ms = 0;
};

bool load_config(const std::filesystem::path& path, LoaderConfig* out,
                 std::string* error, std::vector<std::string>* warnings);
bool parse_log_level(const std::string& text, LogLevel* out);

}  // namespace sn2
