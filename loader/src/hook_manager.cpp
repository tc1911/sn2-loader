#include "hook_manager.h"

#include "loader.h"

#include <MinHook.h>

#include <cstddef>
#include <cstdio>
#include <mutex>
#include <utility>

namespace sn2 {
namespace {

struct HookEntry {
    std::string name;
    std::string plugin;
    void* target = nullptr;
    void* trampoline = nullptr;
    bool enabled = false;
};

std::mutex g_mutex;
bool g_initialized = false;
std::vector<HookEntry> g_hooks;

const char* status_name(MH_STATUS status) {
    switch (status) {
        case MH_OK: return "MH_OK";
        case MH_ERROR_ALREADY_INITIALIZED: return "MH_ERROR_ALREADY_INITIALIZED";
        case MH_ERROR_NOT_INITIALIZED: return "MH_ERROR_NOT_INITIALIZED";
        case MH_ERROR_ALREADY_CREATED: return "MH_ERROR_ALREADY_CREATED";
        case MH_ERROR_NOT_CREATED: return "MH_ERROR_NOT_CREATED";
        case MH_ERROR_ENABLED: return "MH_ERROR_ENABLED";
        case MH_ERROR_DISABLED: return "MH_ERROR_DISABLED";
        case MH_ERROR_NOT_EXECUTABLE: return "MH_ERROR_NOT_EXECUTABLE";
        case MH_ERROR_UNSUPPORTED_FUNCTION: return "MH_ERROR_UNSUPPORTED_FUNCTION";
        case MH_ERROR_MEMORY_ALLOC: return "MH_ERROR_MEMORY_ALLOC";
        case MH_ERROR_MEMORY_PROTECT: return "MH_ERROR_MEMORY_PROTECT";
        case MH_ERROR_MODULE_NOT_FOUND: return "MH_ERROR_MODULE_NOT_FOUND";
        case MH_ERROR_FUNCTION_NOT_FOUND: return "MH_ERROR_FUNCTION_NOT_FOUND";
        default: return "MH_ERROR_UNKNOWN";
    }
}

void set_error(std::string* error, const char* action, MH_STATUS status) {
    if (error) {
        *error = std::string(action) + ": " + status_name(status);
    }
}

// Hooks may only target the game executable. Patching a DLL's code (or an
// address outside any image) is either a plugin bug or an attempt to take over
// another module, so reject it before MinHook starts writing.
bool inside_main_image(void* target) {
    if (target == nullptr) {
        return false;
    }
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (base == 0) {
        return false;
    }
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return false;
    }
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
        base + static_cast<std::uintptr_t>(dos->e_lfanew));
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return false;
    }
    const auto address = reinterpret_cast<std::uintptr_t>(target);
    return address >= base && address < base + nt->OptionalHeader.SizeOfImage;
}

HookEntry* find_locked(void* target) {
    for (HookEntry& entry : g_hooks) {
        if (entry.target == target) {
            return &entry;
        }
    }
    return nullptr;
}

bool remove_at_locked(std::size_t index, std::string* error) {
    HookEntry& entry = g_hooks[index];
    if (entry.enabled) {
        const MH_STATUS disable = MH_DisableHook(entry.target);
        if (disable != MH_OK) {
            set_error(error, "MH_DisableHook", disable);
            return false;
        }
    }
    const MH_STATUS remove = MH_RemoveHook(entry.target);
    if (remove != MH_OK) {
        set_error(error, "MH_RemoveHook", remove);
        return false;
    }
    g_hooks.erase(g_hooks.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

}  // namespace

bool hooks_init(std::string* error) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_initialized) {
        return true;
    }
    const MH_STATUS status = MH_Initialize();
    if (status != MH_OK) {
        set_error(error, "MH_Initialize", status);
        return false;
    }
    g_initialized = true;
    return true;
}

void hooks_shutdown() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_initialized) {
        return;
    }
    for (HookEntry& entry : g_hooks) {
        if (entry.enabled) {
            MH_DisableHook(entry.target);
        }
        MH_RemoveHook(entry.target);
    }
    g_hooks.clear();
    MH_Uninitialize();
    g_initialized = false;
}

bool hook_create(const char* name, void* target, void* detour, void** original,
                 std::string* error) {
    if (!target || !detour) {
        if (error) {
            *error = "hook target and detour must not be null";
        }
        return false;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_initialized) {
        if (error) {
            *error = "hook manager is not initialized";
        }
        return false;
    }
    if (!inside_main_image(target)) {
        if (error) {
            *error = "hook target is outside the game executable";
        }
        return false;
    }
    if (find_locked(target)) {
        if (error) {
            *error = "hook already installed at this address";
        }
        return false;
    }
    void* trampoline = nullptr;
    const MH_STATUS status = MH_CreateHook(target, detour, &trampoline);
    if (status != MH_OK) {
        set_error(error, "MH_CreateHook", status);
        return false;
    }
    HookEntry entry;
    entry.name = name ? name : "<unnamed>";
    entry.plugin = current_plugin();
    entry.target = target;
    entry.trampoline = trampoline;
    g_hooks.push_back(std::move(entry));
    if (original) {
        *original = trampoline;
    }
    return true;
}

bool hook_enable(void* target, std::string* error) {
    std::lock_guard<std::mutex> lock(g_mutex);
    HookEntry* entry = find_locked(target);
    if (!entry) {
        if (error) {
            *error = "hook not created at this address";
        }
        return false;
    }
    if (entry->enabled) {
        return true;
    }
    const MH_STATUS status = MH_EnableHook(target);
    if (status != MH_OK) {
        set_error(error, "MH_EnableHook", status);
        return false;
    }
    entry->enabled = true;
    return true;
}

bool hook_install(const char* name, void* target, void* detour, void** original,
                  std::string* error) {
    if (!hook_create(name, target, detour, original, error)) {
        return false;
    }
    if (!hook_enable(target, error)) {
        hook_remove(target, nullptr);
        return false;
    }
    return true;
}

bool hook_remove(void* target, std::string* error) {
    std::lock_guard<std::mutex> lock(g_mutex);
    HookEntry* entry = find_locked(target);
    if (!entry) {
        if (error) {
            *error = "hook not installed at this address";
        }
        return false;
    }
    if (!entry->plugin.empty() && entry->plugin != current_plugin()) {
        if (error) {
            *error = "hook is owned by plugin '" + entry->plugin + "'";
        }
        return false;
    }
    return remove_at_locked(
        static_cast<std::size_t>(entry - g_hooks.data()), error);
}

bool hooks_remove_plugin(const std::string& plugin, std::string* error) {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (std::size_t i = 0; i < g_hooks.size();) {
        if (g_hooks[i].plugin != plugin) {
            ++i;
            continue;
        }
        if (!remove_at_locked(i, error)) {
            return false;
        }
    }
    return true;
}

std::vector<HookInfo> hooks_list() {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::vector<HookInfo> result;
    result.reserve(g_hooks.size());
    for (const HookEntry& entry : g_hooks) {
        result.push_back({entry.name, entry.plugin, entry.target, entry.trampoline});
    }
    return result;
}

std::string hooks_describe() {
    const std::vector<HookInfo> hooks = hooks_list();
    if (hooks.empty()) {
        return "hooks: 0 installed";
    }
    std::string text = "hooks: " + std::to_string(hooks.size());
    for (const HookInfo& hook : hooks) {
        const std::string label =
            hook.plugin.empty() ? hook.name : hook.plugin + "/" + hook.name;
        char line[256] = {};
        std::snprintf(line, sizeof(line), "\n  %s target=%p trampoline=%p",
                      label.c_str(), hook.target, hook.trampoline);
        text += line;
    }
    return text;
}

}  // namespace sn2
