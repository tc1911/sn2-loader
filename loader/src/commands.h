#pragma once

#include "config.h"
#include "sn2/sn2.h"

#include <functional>
#include <string>
#include <vector>

namespace sn2 {

struct CommandInfo {
    std::string name;
    std::string help;
    std::string plugin;
};

using PluginNameProvider = std::function<std::vector<std::string>()>;
using TextProvider = std::function<std::string()>;
using SymbolLookup = std::function<std::string(const std::string&)>;
using PluginScope = std::function<std::string(const std::string&)>;

void commands_init(const LoaderConfig& config, PluginNameProvider plugin_names);
void commands_shutdown();
void commands_set_hooks_provider(TextProvider provider);
void commands_set_symbols_provider(TextProvider list, SymbolLookup lookup);
void commands_set_plugin_scope(PluginScope scope);

int commands_register(const std::string& plugin, const char* name,
                      const char* help, Sn2CommandFn fn, void* user);
void commands_remove_plugin(const std::string& plugin);

std::string commands_execute(const std::string& line);
std::vector<CommandInfo> commands_list();

}  // namespace sn2
