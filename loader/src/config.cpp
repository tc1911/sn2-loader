#include "config.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <fstream>
#include <system_error>

namespace sn2 {
namespace {

std::string trim(const std::string& text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return std::string();
    }
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::string lower(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

std::string unquote(const std::string& text) {
    if (text.size() >= 2 && ((text.front() == '"' && text.back() == '"') ||
                             (text.front() == '\'' && text.back() == '\''))) {
        return text.substr(1, text.size() - 2);
    }
    return text;
}

bool parse_bool(const std::string& text, bool* out) {
    const std::string value = lower(text);
    if (value == "1" || value == "true" || value == "yes" || value == "on") {
        *out = true;
        return true;
    }
    if (value == "0" || value == "false" || value == "no" || value == "off") {
        *out = false;
        return true;
    }
    return false;
}

bool parse_int(const std::string& text, int* out) {
    int value = 0;
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto result = std::from_chars(begin, end, value);
    if (result.ec != std::errc() || result.ptr != end) {
        return false;
    }
    *out = value;
    return true;
}

}  // namespace

bool parse_log_level(const std::string& text, LogLevel* out) {
    const std::string value = lower(text);
    if (value == "trace") {
        *out = LogLevel::Trace;
    } else if (value == "debug") {
        *out = LogLevel::Debug;
    } else if (value == "info") {
        *out = LogLevel::Info;
    } else if (value == "warn" || value == "warning") {
        *out = LogLevel::Warn;
    } else if (value == "error") {
        *out = LogLevel::Error;
    } else {
        return false;
    }
    return true;
}

bool load_config(const std::filesystem::path& path, LoaderConfig* out,
                 std::string* error, std::vector<std::string>* warnings) {
    if (out == nullptr) {
        return false;
    }

    std::error_code ec;
    const bool exists = std::filesystem::exists(path, ec);
    if (ec) {
        if (error != nullptr) {
            *error = "cannot stat config: " + ec.message();
        }
        return false;
    }
    if (!exists) {
        if (warnings != nullptr) {
            warnings->push_back("config not found, using defaults");
        }
        return true;
    }

    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (error != nullptr) {
            *error = "cannot open config file";
        }
        return false;
    }

    LoaderConfig parsed = *out;
    std::string line;
    std::size_t line_number = 0;
    bool first_line = true;

    while (std::getline(in, line)) {
        ++line_number;
        if (first_line && line.size() >= 3 &&
            static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB &&
            static_cast<unsigned char>(line[2]) == 0xBF) {
            line.erase(0, 3);
        }
        first_line = false;

        const std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') {
            continue;
        }
        if (trimmed.front() == '[' && trimmed.back() == ']') {
            const std::string section = lower(trim(trimmed.substr(1, trimmed.size() - 2)));
            if (section != "loader") {
                if (warnings != nullptr) {
                    warnings->push_back("line " + std::to_string(line_number) +
                                        ": ignoring section [" + section + "]");
                }
            }
            continue;
        }

        const std::size_t equals = trimmed.find('=');
        if (equals == std::string::npos) {
            if (error != nullptr) {
                *error = "line " + std::to_string(line_number) + ": expected key=value";
            }
            return false;
        }

        const std::string key = lower(trim(trimmed.substr(0, equals)));
        const std::string value = unquote(trim(trimmed.substr(equals + 1)));
        if (key.empty()) {
            if (error != nullptr) {
                *error = "line " + std::to_string(line_number) + ": empty key";
            }
            return false;
        }

        if (key == "console_enabled") {
            if (!parse_bool(value, &parsed.console_enabled)) {
                if (error != nullptr) {
                    *error = "line " + std::to_string(line_number) +
                             ": console_enabled must be true or false";
                }
                return false;
            }
        } else if (key == "console_key") {
            if (value.empty() || value.size() > 16) {
                if (error != nullptr) {
                    *error = "line " + std::to_string(line_number) +
                             ": console_key must be 1..16 bytes";
                }
                return false;
            }
            parsed.console_key = value;
        } else if (key == "log_level") {
            LogLevel level = LogLevel::Info;
            if (!parse_log_level(value, &level)) {
                if (error != nullptr) {
                    *error = "line " + std::to_string(line_number) +
                             ": log_level must be trace/debug/info/warn/error";
                }
                return false;
            }
            parsed.log_level = lower(value);
        } else if (key == "safe_mode") {
            if (!parse_bool(value, &parsed.safe_mode)) {
                if (error != nullptr) {
                    *error = "line " + std::to_string(line_number) +
                             ": safe_mode must be true or false";
                }
                return false;
            }
        } else if (key == "plugin_load_delay_ms") {
            if (!parse_int(value, &parsed.plugin_load_delay_ms) ||
                parsed.plugin_load_delay_ms < 0 ||
                parsed.plugin_load_delay_ms > 60000) {
                if (error != nullptr) {
                    *error = "line " + std::to_string(line_number) +
                             ": plugin_load_delay_ms must be 0..60000";
                }
                return false;
            }
        } else if (warnings != nullptr) {
            warnings->push_back("line " + std::to_string(line_number) +
                                ": unknown key '" + key + "'");
        }
    }

    if (in.bad()) {
        if (error != nullptr) {
            *error = "cannot read config file";
        }
        return false;
    }

    *out = parsed;
    return true;
}

}  // namespace sn2
