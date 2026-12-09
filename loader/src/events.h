#pragma once

#include <sn2/sn2.h>

#include <string>

namespace sn2::events {

// Loader-owned world tick dispatcher. Several plugins need per-frame game-thread
// work, but only one MinHook client may own an entry point, so the loader owns
// UWorld::Tick and fans it out.
bool register_world_tick(const std::string& plugin, Sn2WorldTickFn fn, void* user,
                         std::string* error);
void remove_plugin(const std::string& plugin);
bool world_tick_hook_active();

}  // namespace sn2::events
