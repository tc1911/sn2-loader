#include "commands.h"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "line " << line << ": CHECK failed: " << expression
                  << "\n";
        ++failures;
    }
}

int g_argc = 0;
std::vector<std::string> g_args;
std::string g_scope;
std::string g_plugin_seen;

void throwing_command(int, const char* const*, void*) {
    throw std::runtime_error("boom");
}

void test_command(int argc, const char* const* argv, void*) {
    g_plugin_seen = g_scope;
    g_argc = argc;
    g_args.clear();
    for (int i = 0; i < argc; ++i) {
        g_args.push_back(argv[i] != nullptr ? argv[i] : "");
    }
}

}  // namespace

#define CHECK(condition) check((condition), #condition, __LINE__)

int main() {
    using namespace sn2;

    LoaderConfig config;
    config.console_enabled = false;
    config.console_key = "F2";
    config.log_level = "debug";
    config.safe_mode = true;
    config.plugin_load_delay_ms = 42;

    commands_init(config, []() {
        return std::vector<std::string>{"hello 0.1.0"};
    });

    CHECK(commands_execute("version").find("SN2Loader") != std::string::npos);
    CHECK(commands_execute("config").find("console_key=F2") != std::string::npos);
    CHECK(commands_execute("mods").find("hello 0.1.0") != std::string::npos);

    CHECK(commands_register("test", "hello", "print hello", &test_command,
                            nullptr) == 0);
    commands_set_plugin_scope([](const std::string& id) {
        const std::string previous = g_scope;
        g_scope = id;
        return previous;
    });
    CHECK(g_argc == 0);
    CHECK(commands_execute("hello one two").empty());
    CHECK(g_argc == 3);
    CHECK(g_args.size() == 3);
    CHECK(g_args[1] == "one");
    CHECK(g_args[2] == "two");
    CHECK(g_plugin_seen == "test");
    CHECK(g_scope.empty());

    const std::string help = commands_execute("help");
    CHECK(help.find("commands:") != std::string::npos);
    CHECK(help.find("hello [test]") != std::string::npos);
    CHECK(commands_execute("help hello").find("print hello") != std::string::npos);

    CHECK(commands_register("test", "hello", "dup", &test_command, nullptr) == 2);
    CHECK(commands_register("test", "help", "reserved", &test_command, nullptr) == 2);
    CHECK(commands_register("test", "bad name", "bad", &test_command, nullptr) == 1);
    CHECK(commands_register("", "orphan", "bad", &test_command, nullptr) == 1);

    CHECK(commands_execute("echo \"a b\" c") == "a b c");
    CHECK(commands_execute("echo 'x y'").find("x y") != std::string::npos);
    CHECK(commands_execute("echo \"unterminated").find("error:") == 0);
    CHECK(commands_execute("nope").find("unknown command") == 0);
    CHECK(commands_register("test", "boom", "throw", &throwing_command,
                            nullptr) == 0);
    CHECK(commands_execute("boom").find("command threw") != std::string::npos);
    CHECK(commands_execute("clear").empty());

    commands_remove_plugin("test");
    CHECK(commands_execute("hello").find("unknown command") == 0);

    commands_shutdown();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
