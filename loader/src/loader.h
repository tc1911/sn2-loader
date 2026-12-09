#pragma once

#include <string>

namespace sn2 {

void run_loader(void* module, void* ready_event);
void shutdown_loader();
void set_current_plugin(const std::string& id);
const std::string& current_plugin();
void remove_commands_for_plugin(const std::string& id);

}  // namespace sn2
