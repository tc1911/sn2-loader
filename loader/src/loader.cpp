#include "loader.h"

#include "commands.h"
#include "config.h"
#include "crashlog.h"
#include "events.h"
#include "hook_manager.h"
#include "log.h"
#include "overlay.h"
#include "paths.h"
#include "plugin_loader.h"
#include "symbols.h"
#include "sn2/sn2.h"

#include <windows.h>

#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#ifndef SN2_LOADER_VERSION
#define SN2_LOADER_VERSION "0.1.0-dev"
#endif

namespace sn2 {
namespace {

std::vector<LoadedPlugin> g_plugins;
thread_local std::string g_current_plugin;

std::vector<std::string> plugin_names() {
    std::vector<std::string> names;
    names.reserve(g_plugins.size());
    for (const LoadedPlugin& plugin : g_plugins) {
        names.push_back(plugin.manifest.id + " " + plugin.manifest.version);
    }
    return names;
}

}  // namespace

void set_current_plugin(const std::string& id) {
    g_current_plugin = id;
}

const std::string& current_plugin() {
    return g_current_plugin;
}

void remove_commands_for_plugin(const std::string& id) {
    commands_remove_plugin(id);
}

extern "C" const char* sn2_api_loader_version() {
    return SN2_LOADER_VERSION;
}

extern "C" void sn2_api_log(int level, const char* message) {
    LogLevel log_level = LogLevel::Info;
    if (level <= 0) {
        log_level = LogLevel::Trace;
    } else if (level == 1) {
        log_level = LogLevel::Debug;
    } else if (level == 2) {
        log_level = LogLevel::Info;
    } else if (level == 3) {
        log_level = LogLevel::Warn;
    } else {
        log_level = LogLevel::Error;
    }
    std::string text = message != nullptr ? message : "";
    if (text.size() > 2048) {
        text.resize(2048);
    }
    log_write(log_level, current_plugin(), text);
}

extern "C" int sn2_api_register_command(const char* name, const char* help,
                                        Sn2CommandFn fn, void* user) {
    const std::string plugin = current_plugin();
    if (plugin.empty()) {
        return 3;
    }
    const int result = commands_register(plugin, name, help, fn, user);
    if (result == 0) {
        log_write(LogLevel::Info, plugin,
                  "registered command '" + std::string(name) + "'");
    }
    return result;
}

extern "C" int sn2_api_hook_install(const char* name, void* target,
                                    void* detour, void** original) {
    // Hooks may be installed from a plugin callback (no plugin context); they
    // are then owned by the loader and survive plugin error cleanup.
    const std::string plugin = current_plugin();
    std::string error;
    if (!hook_install(name, target, detour, original, &error)) {
        log_write(LogLevel::Error, plugin, "hook_install: " + error);
        return 1;
    }
    log_write(LogLevel::Info, plugin,
              "installed hook '" + std::string(name ? name : "<unnamed>") + "'");
    return 0;
}

extern "C" int sn2_api_hook_remove(void* target) {
    const std::string plugin = current_plugin();
    if (plugin.empty()) {
        return 3;
    }
    std::string error;
    if (!hook_remove(target, &error)) {
        log_write(LogLevel::Error, plugin, "hook_remove: " + error);
        return 1;
    }
    log_write(LogLevel::Info, plugin, "removed hook");
    return 0;
}

extern "C" void sn2_api_print(const char* text) {
    const std::string plugin = current_plugin();
    std::string message = text != nullptr ? text : "";
    if (!plugin.empty()) {
        message = "[" + plugin + "] " + message;
    }
    shell_print(message);
    log_write(LogLevel::Info, plugin, text != nullptr ? text : "");
}

extern "C" int sn2_api_register_draw(Sn2DrawFn fn, void* user) {
    const std::string plugin = current_plugin();
    if (plugin.empty()) {
        return 3;
    }
    std::string error;
    if (!overlay_register_draw(plugin, fn, user, &error)) {
        log_write(LogLevel::Error, plugin, "register_draw: " + error);
        return 1;
    }
    log_write(LogLevel::Info, plugin, "registered draw callback");
    return 0;
}

extern "C" void* sn2_api_resolve_symbol(const char* name) {
    if (name == nullptr) {
        return nullptr;
    }
    return resolve_symbol(name);
}

extern "C" int sn2_api_register_world_tick(Sn2WorldTickFn fn, void* user) {
    const std::string plugin = current_plugin();
    if (plugin.empty()) {
        return 3;
    }
    std::string error;
    if (!events::register_world_tick(plugin, fn, user, &error)) {
        log_write(LogLevel::Error, plugin, "register_world_tick: " + error);
        return 1;
    }
    log_write(LogLevel::Info, plugin, "registered world tick callback");
    return 0;
}

Sn2Api g_api = {
    sizeof(Sn2Api),
    SN2_ABI_VERSION,
    &sn2_api_loader_version,
    &sn2_api_log,
    &sn2_api_register_command,
    &sn2_api_hook_install,
    &sn2_api_hook_remove,
    &sn2_api_print,
    &sn2_api_register_draw,
    &sn2_api_resolve_symbol,
    &sn2_api_register_world_tick,
};

void run_loader(void* module, void* ready_event) {
    try {
        LoaderPaths paths;
        std::string error;
        std::vector<std::string> warnings;
        if (!init_paths(module, paths, error, warnings)) {
            const std::string message = "SN2Loader: " + error + "\n";
            OutputDebugStringA(message.c_str());
            if (ready_event != nullptr) {
                SetEvent(static_cast<HANDLE>(ready_event));
            }
            return;
        }

        crashlog_set_directory(paths.logs.c_str());
        crashlog_install();
        if (!log_init(paths.logs)) {
            OutputDebugStringA("SN2Loader: cannot open log file\n");
            if (ready_event != nullptr) {
                SetEvent(static_cast<HANDLE>(ready_event));
            }
            return;
        }

        log_write(LogLevel::Info, "", "loader starting");
        for (const auto& warning : warnings) {
            log_write(LogLevel::Warn, "", warning);
        }
        log_write(LogLevel::Info, "", "base=" + path_to_utf8(paths.base));
        log_write(LogLevel::Info, "", "mods=" + path_to_utf8(paths.mods));
        log_write(LogLevel::Info, "", "logs=" + path_to_utf8(paths.logs));
        log_write(LogLevel::Info, "", "config=" + path_to_utf8(paths.config));

        LoaderConfig config;
        std::string config_error;
        std::vector<std::string> config_warnings;
        if (!load_config(paths.config / "loader.ini", &config, &config_error,
                         &config_warnings)) {
            log_write(LogLevel::Warn, "",
                      "config: " + config_error + " (using defaults)");
        }
        for (const std::string& warning : config_warnings) {
            log_write(LogLevel::Warn, "", "config: " + warning);
        }
        LogLevel level = LogLevel::Info;
        if (parse_log_level(config.log_level, &level)) {
            log_set_level(level);
        }

        std::string hook_error;
        if (!hooks_init(&hook_error)) {
            log_write(LogLevel::Error, "", "hook manager: " + hook_error);
        } else {
            crashlog_hook_asserts();
        }

        commands_init(config, &plugin_names);
        commands_set_hooks_provider(&hooks_describe);
        commands_set_symbols_provider(&symbols_describe, &symbols_lookup_text);
        commands_set_plugin_scope([](const std::string& id) {
            const std::string previous = current_plugin();
            set_current_plugin(id);
            return previous;
        });

        if (config.safe_mode) {
            log_write(LogLevel::Warn, "",
                      "safe mode: overlay and plugin loading disabled");
        } else {
            std::string overlay_error;
            if (!overlay_init(config, &overlay_error)) {
                log_write(LogLevel::Warn, "", "overlay: " + overlay_error);
            }

            const std::filesystem::path crash_flag =
                paths.config / "plugins.loading";
            std::error_code flag_ec;
            const bool crashed_last_run =
                std::filesystem::exists(crash_flag, flag_ec);
            if (crashed_last_run) {
                log_write(LogLevel::Warn, "",
                          "plugins were loading when the last session ended "
                          "(crash?); skipping plugins for this run");
                std::filesystem::remove(crash_flag, flag_ec);
            }

            if (!crashed_last_run) {
                if (config.plugin_load_delay_ms > 0) {
                    Sleep(static_cast<DWORD>(config.plugin_load_delay_ms));
                }
                {
                    std::ofstream marker(crash_flag, std::ios::binary);
                    marker << "loading";
                }
                g_plugins = load_plugins(paths.mods, g_api);
                std::filesystem::remove(crash_flag, flag_ec);
            }
        }

        log_write(LogLevel::Info, "",
                  "loader ready: " + std::to_string(g_plugins.size()) +
                      " plugin(s), " + std::to_string(commands_list().size()) +
                      " command(s)");
    } catch (const std::exception& exception) {
        log_write(LogLevel::Error, "",
                  std::string("fatal: ") + exception.what());
    } catch (...) {
        log_write(LogLevel::Error, "", "fatal: unknown exception");
    }

    if (ready_event != nullptr) {
        SetEvent(static_cast<HANDLE>(ready_event));
    }
}

void shutdown_loader() {
    log_write(LogLevel::Info, "", "loader shutting down");
    overlay_shutdown();
    hooks_shutdown();
    commands_shutdown();
    log_shutdown();
}

}  // namespace sn2
