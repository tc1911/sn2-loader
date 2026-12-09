#include "commands.h"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#ifndef SN2_LOADER_VERSION
#define SN2_LOADER_VERSION "0.1.0-dev"
#endif

namespace sn2 {
namespace {

struct Command {
    std::string name;
    std::string help;
    std::string plugin;
    Sn2CommandFn fn = nullptr;
    void* user = nullptr;
    std::function<std::string(int, const char* const*)> builtin;
};

std::mutex g_mutex;
std::vector<Command> g_commands;
LoaderConfig g_config;
PluginNameProvider g_plugin_names;
TextProvider g_hooks_provider;
TextProvider g_symbols_provider;
SymbolLookup g_symbol_lookup;
PluginScope g_plugin_scope;

bool valid_command_name(const std::string& name) {
    if (name.empty() || name.size() > 48) {
        return false;
    }
    for (std::size_t i = 0; i < name.size(); ++i) {
        const char c = name[i];
        const bool allowed = (c >= 'a' && c <= 'z') ||
                             (c >= '0' && c <= '9') || c == '_' || c == '-' ||
                             c == '.';
        if (!allowed) {
            return false;
        }
        if (i == 0 && !((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) {
            return false;
        }
    }
    return true;
}

std::vector<std::string> tokenize(const std::string& line, std::string* error) {
    std::vector<std::string> tokens;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() &&
               (line[i] == ' ' || line[i] == '\t' || line[i] == '\r')) {
            ++i;
        }
        if (i >= line.size()) {
            break;
        }

        std::string token;
        if (line[i] == '"' || line[i] == '\'') {
            const char quote = line[i++];
            bool closed = false;
            while (i < line.size()) {
                const char c = line[i++];
                if (c == quote) {
                    closed = true;
                    break;
                }
                if (c == '\\' && i < line.size() &&
                    (line[i] == quote || line[i] == '\\')) {
                    token.push_back(line[i++]);
                } else {
                    token.push_back(c);
                }
            }
            if (!closed) {
                if (error != nullptr) {
                    *error = "unterminated quote";
                }
                return {};
            }
        } else {
            const std::size_t start = i;
            while (i < line.size() && line[i] != ' ' && line[i] != '\t' &&
                   line[i] != '\r') {
                ++i;
            }
            token = line.substr(start, i - start);
        }
        tokens.push_back(std::move(token));
    }
    return tokens;
}

std::string join_args(int argc, const char* const* argv, int first) {
    std::string out;
    for (int i = first; i < argc; ++i) {
        if (!out.empty()) {
            out.push_back(' ');
        }
        out += argv[i] != nullptr ? argv[i] : "";
    }
    return out;
}

void add_builtin_locked(const char* name, const char* help,
                        std::function<std::string(int, const char* const*)> fn) {
    Command command;
    command.name = name;
    command.help = help;
    command.builtin = std::move(fn);
    g_commands.push_back(std::move(command));
}

std::string help_text(int argc, const char* const* argv) {
    const std::vector<CommandInfo> all = commands_list();
    if (argc > 1) {
        for (const CommandInfo& command : all) {
            if (command.name == argv[1]) {
                return command.name + " - " + command.help +
                       (command.plugin.empty() ? "" : " [" + command.plugin + "]");
            }
        }
        return std::string("unknown command '") + argv[1] + "'";
    }

    std::ostringstream out;
    out << "commands:\n";
    for (const CommandInfo& command : all) {
        if (!command.plugin.empty()) {
            continue;
        }
        out << "  " << command.name;
        if (!command.help.empty()) {
            out << " - " << command.help;
        }
        out << "\n";
    }

    bool has_plugin_commands = false;
    for (const CommandInfo& command : all) {
        if (!command.plugin.empty()) {
            has_plugin_commands = true;
            break;
        }
    }
    if (has_plugin_commands) {
        out << "plugin commands:\n";
        for (const CommandInfo& command : all) {
            if (command.plugin.empty()) {
                continue;
            }
            out << "  " << command.name << " [" << command.plugin << "]";
            if (!command.help.empty()) {
                out << " - " << command.help;
            }
            out << "\n";
        }
    }
    return out.str();
}

std::string mods_text() {
    const std::vector<std::string> names =
        g_plugin_names != nullptr ? g_plugin_names() : std::vector<std::string>();
    if (names.empty()) {
        return "no plugins loaded";
    }
    std::ostringstream out;
    out << "loaded plugins:\n";
    for (const std::string& name : names) {
        out << "  " << name << "\n";
    }
    return out.str();
}

std::string config_text() {
    std::ostringstream out;
    out << "console_enabled=" << (g_config.console_enabled ? "true" : "false") << "\n"
        << "console_key=" << g_config.console_key << "\n"
        << "log_level=" << g_config.log_level << "\n"
        << "safe_mode=" << (g_config.safe_mode ? "true" : "false") << "\n"
        << "plugin_load_delay_ms=" << g_config.plugin_load_delay_ms;
    return out.str();
}

std::string commands_names_text() {
    const std::vector<CommandInfo> all = commands_list();
    std::ostringstream out;
    for (const CommandInfo& command : all) {
        out << command.name << "\n";
    }
    return out.str();
}

}  // namespace

void commands_init(const LoaderConfig& config, PluginNameProvider plugin_names) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_config = config;
    g_plugin_names = std::move(plugin_names);
    g_commands.clear();

    add_builtin_locked("help", "show this help or help <command>", &help_text);
    add_builtin_locked("?", "alias for help", &help_text);
    add_builtin_locked("clear", "clear the console", [](int, const char* const*) {
        return std::string();
    });
    add_builtin_locked("cls", "alias for clear", [](int, const char* const*) {
        return std::string();
    });
    add_builtin_locked("version", "show the loader version",
                       [](int, const char* const*) {
                           return std::string("SN2Loader ") + SN2_LOADER_VERSION;
                       });
    add_builtin_locked("mods", "list loaded plugins", [](int, const char* const*) {
        return mods_text();
    });
    add_builtin_locked("plugins", "alias for mods", [](int, const char* const*) {
        return mods_text();
    });
    add_builtin_locked("commands", "list command names",
                       [](int, const char* const*) {
                           return commands_names_text();
                       });
    add_builtin_locked("hooks", "show hook manager status",
                       [](int, const char* const*) {
                           return g_hooks_provider != nullptr
                                      ? g_hooks_provider()
                                      : std::string("hook manager not available");
                       });
    add_builtin_locked("symbols", "list symbols or symbols <name>",
                       [](int argc, const char* const* argv) {
                           if (argc > 1) {
                               return g_symbol_lookup != nullptr
                                          ? g_symbol_lookup(argv[1])
                                          : std::string("symbol resolver not available");
                           }
                           return g_symbols_provider != nullptr
                                      ? g_symbols_provider()
                                      : std::string("symbol resolver not available");
                       });
    add_builtin_locked("config", "show the running config",
                       [](int, const char* const*) {
                           return config_text();
                       });
    add_builtin_locked("reload", "reload config and plugins",
                       [](int, const char* const*) {
                           return std::string("reload is not implemented yet");
                       });
    add_builtin_locked("echo", "print the arguments",
                       [](int argc, const char* const* argv) {
                           return join_args(argc, argv, 1);
                       });
}

void commands_shutdown() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_commands.clear();
    g_plugin_names = nullptr;
    g_hooks_provider = nullptr;
    g_symbols_provider = nullptr;
    g_symbol_lookup = nullptr;
    g_plugin_scope = nullptr;
}

void commands_set_hooks_provider(TextProvider provider) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_hooks_provider = std::move(provider);
}

void commands_set_symbols_provider(TextProvider list, SymbolLookup lookup) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_symbols_provider = std::move(list);
    g_symbol_lookup = std::move(lookup);
}

void commands_set_plugin_scope(PluginScope scope) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_plugin_scope = std::move(scope);
}

int commands_register(const std::string& plugin, const char* name,
                      const char* help, Sn2CommandFn fn, void* user) {
    if (plugin.empty() || name == nullptr || fn == nullptr) {
        return 1;
    }
    std::string command_name(name);
    if (!valid_command_name(command_name)) {
        return 1;
    }
    std::string command_help = help != nullptr ? help : "";
    if (command_help.size() > 256) {
        return 1;
    }

    std::lock_guard<std::mutex> lock(g_mutex);
    for (const Command& command : g_commands) {
        if (command.name == command_name) {
            return 2;
        }
    }
    Command command;
    command.name = std::move(command_name);
    command.help = std::move(command_help);
    command.plugin = plugin;
    command.fn = fn;
    command.user = user;
    g_commands.push_back(std::move(command));
    return 0;
}

void commands_remove_plugin(const std::string& plugin) {
    if (plugin.empty()) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    g_commands.erase(
        std::remove_if(g_commands.begin(), g_commands.end(),
                       [&plugin](const Command& command) {
                           return command.plugin == plugin;
                       }),
        g_commands.end());
}

std::string commands_execute(const std::string& line) {
    std::string token_error;
    const std::vector<std::string> tokens = tokenize(line, &token_error);
    if (!token_error.empty()) {
        return "error: " + token_error;
    }
    if (tokens.empty()) {
        return std::string();
    }

    Command command;
    PluginScope plugin_scope;
    bool found = false;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (const Command& candidate : g_commands) {
            if (candidate.name == tokens[0]) {
                command = candidate;
                found = true;
                break;
            }
        }
        plugin_scope = g_plugin_scope;
    }
    if (!found) {
        return "unknown command '" + tokens[0] + "' - type help";
    }

    std::vector<const char*> argv;
    argv.reserve(tokens.size());
    for (const std::string& token : tokens) {
        argv.push_back(token.c_str());
    }

    std::string previous_plugin;
    if (plugin_scope && !command.plugin.empty()) {
        previous_plugin = plugin_scope(command.plugin);
    }

    std::string result;
    try {
        if (command.builtin) {
            result = command.builtin(static_cast<int>(argv.size()), argv.data());
        } else if (command.fn != nullptr) {
            command.fn(static_cast<int>(argv.size()), argv.data(), command.user);
        } else {
            result = "command '" + tokens[0] + "' is not executable";
        }
    } catch (const std::exception& exception) {
        result = std::string("error: command threw: ") + exception.what();
    } catch (...) {
        result = "error: command threw an unknown exception";
    }

    if (plugin_scope && !command.plugin.empty()) {
        plugin_scope(previous_plugin);
    }
    return result;
}

std::vector<CommandInfo> commands_list() {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::vector<CommandInfo> out;
    out.reserve(g_commands.size());
    for (const Command& command : g_commands) {
        out.push_back(CommandInfo{command.name, command.help, command.plugin});
    }
    return out;
}

}  // namespace sn2
