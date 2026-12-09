#include "events.h"

#include "hook_manager.h"
#include "loader.h"
#include "log.h"
#include "symbols.h"

#include <atomic>
#include <mutex>
#include <vector>

namespace sn2::events {
namespace {

struct Entry {
    std::string plugin;
    Sn2WorldTickFn fn = nullptr;
    void* user = nullptr;
};

std::mutex g_mutex;
std::vector<Entry> g_entries;
void* g_target = nullptr;
void* g_original = nullptr;

using WorldTickFn = void (*)(void* world, int32_t tickType, float deltaSeconds);

void dispatch(void* world, int32_t tick_type, float delta_seconds) {
    static std::atomic<long> calls{0};
    const long n = calls.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n == 1) {
        log_write(LogLevel::Info, "", "world tick dispatch is live");
    }
    if (n % 600 == 0) {
        log_write(LogLevel::Debug, "",
                  "world tick dispatch #" + std::to_string(n));
    }
    if (g_original != nullptr) {
        reinterpret_cast<WorldTickFn>(g_original)(world, tick_type, delta_seconds);
    }

    std::vector<Entry> entries;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        entries = g_entries;
    }
    for (const Entry& entry : entries) {
        try {
            entry.fn(world, tick_type, delta_seconds, entry.user);
        } catch (...) {
            log_write(LogLevel::Error, entry.plugin,
                      "world tick callback threw an exception");
        }
    }
}

bool ensure_hook(std::string* error) {
    if (g_target != nullptr) {
        return true;
    }
    void* target = resolve_symbol("UWorld::Tick");
    if (target == nullptr) {
        if (error != nullptr) {
            *error = "UWorld::Tick is not in the symbol table";
        }
        return false;
    }

    // The dispatcher belongs to the loader, not to whichever plugin happened to
    // register first, so plugin hook cleanup never removes it.
    const std::string previous = current_plugin();
    set_current_plugin("");
    void* original = nullptr;
    const bool ok = hook_install("loader:UWorld::Tick", target,
                                 reinterpret_cast<void*>(&dispatch), &original, error);
    set_current_plugin(previous);
    if (!ok) {
        return false;
    }
    g_target = target;
    g_original = original;
    log_write(LogLevel::Info, "", "world tick dispatcher installed");
    return true;
}

}  // namespace

bool register_world_tick(const std::string& plugin, Sn2WorldTickFn fn, void* user,
                         std::string* error) {
    if (plugin.empty() || fn == nullptr) {
        if (error != nullptr) {
            *error = "plugin id and callback are required";
        }
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (const Entry& entry : g_entries) {
            if (entry.plugin == plugin && entry.fn == fn && entry.user == user) {
                return true;
            }
        }
    }
    if (!ensure_hook(error)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    g_entries.push_back(Entry{plugin, fn, user});
    return true;
}

void remove_plugin(const std::string& plugin) {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (std::size_t i = 0; i < g_entries.size();) {
        if (g_entries[i].plugin == plugin) {
            g_entries.erase(g_entries.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
}

bool world_tick_hook_active() {
    return g_target != nullptr;
}

}  // namespace sn2::events
