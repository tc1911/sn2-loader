#include "config.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

int failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "line " << line << ": CHECK failed: " << expression
                  << "\n";
        ++failures;
    }
}

}  // namespace

#define CHECK(condition) check((condition), #condition, __LINE__)

int main() {
    using namespace sn2;

    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / "sn2loader-config-test";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);

    const std::filesystem::path missing = dir / "missing.ini";
    LoaderConfig config;
    std::string error;
    std::vector<std::string> warnings;
    CHECK(load_config(missing, &config, &error, &warnings));
    CHECK(error.empty());
    CHECK(!warnings.empty());
    CHECK(config.console_enabled);
    CHECK(config.console_key == "~");
    CHECK(config.log_level == "info");

    const std::filesystem::path valid = dir / "valid.ini";
    {
        std::ofstream out(valid, std::ios::binary);
        out << "[loader]\n"
               "# comment\n"
               "; another\n"
               "console_enabled = false\n"
               "console_key = \"F1\"\n"
               "log_level = DEBUG\n"
               "safe_mode = yes\n"
               "plugin_load_delay_ms = 1500\n";
    }
    config = LoaderConfig{};
    error.clear();
    warnings.clear();
    CHECK(load_config(valid, &config, &error, &warnings));
    CHECK(error.empty());
    CHECK(!config.console_enabled);
    CHECK(config.console_key == "F1");
    CHECK(config.log_level == "debug");
    CHECK(config.safe_mode);
    CHECK(config.plugin_load_delay_ms == 1500);

    const std::filesystem::path invalid = dir / "invalid.ini";
    auto expect_bad = [&](const char* text) {
        std::ofstream out(invalid, std::ios::binary);
        out << text;
        out.close();
        LoaderConfig value;
        std::string message;
        CHECK(!load_config(invalid, &value, &message, nullptr));
        CHECK(!message.empty());
    };
    expect_bad("console_enabled\n");
    expect_bad("console_enabled = maybe\n");
    expect_bad("console_key = \n");
    expect_bad("log_level = loud\n");
    expect_bad("plugin_load_delay_ms = -1\n");
    expect_bad("plugin_load_delay_ms = 60001\n");
    expect_bad("plugin_load_delay_ms = 12x\n");

    LogLevel level = LogLevel::Info;
    CHECK(parse_log_level("trace", &level) && level == LogLevel::Trace);
    CHECK(parse_log_level("WARN", &level) && level == LogLevel::Warn);
    CHECK(!parse_log_level("nope", &level));

    std::filesystem::remove_all(dir, ec);
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
