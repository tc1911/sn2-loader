#pragma once

#include <string>
#include <vector>

namespace sn2 {

struct HookInfo {
    std::string name;
    std::string plugin;
    void* target = nullptr;
    void* trampoline = nullptr;
};

// The loader owns the only MinHook instance. Plugins must go through this
// manager so two DLLs never patch the same prologue independently.
bool hooks_init(std::string* error);
void hooks_shutdown();
bool hook_create(const char* name, void* target, void* detour, void** original,
                 std::string* error);
bool hook_enable(void* target, std::string* error);
bool hook_install(const char* name, void* target, void* detour, void** original,
                  std::string* error);
bool hook_remove(void* target, std::string* error);
bool hooks_remove_plugin(const std::string& plugin, std::string* error);
std::vector<HookInfo> hooks_list();
std::string hooks_describe();

}  // namespace sn2
