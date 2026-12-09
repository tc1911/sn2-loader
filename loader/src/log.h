#pragma once

#include <filesystem>
#include <string>

namespace sn2 {

enum class LogLevel { Trace = 0, Debug = 1, Info = 2, Warn = 3, Error = 4 };

bool log_init(const std::filesystem::path& log_dir);
void log_shutdown();
void log_write(LogLevel level, const std::string& plugin, const std::string& message);
void log_set_level(LogLevel level);
LogLevel log_level();
const char* log_level_name(LogLevel level);

}  // namespace sn2
