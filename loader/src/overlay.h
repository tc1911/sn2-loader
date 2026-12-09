#pragma once

#include "config.h"
#include "sn2/sn2.h"

#include <cstddef>
#include <string>

namespace sn2 {

bool overlay_init(const LoaderConfig& config, std::string* error);
void overlay_shutdown();
void overlay_prepare_exit();
bool overlay_register_draw(const std::string& plugin, Sn2DrawFn fn, void* user,
                           std::string* error);
std::size_t overlay_remove_draw_plugin(const std::string& plugin);
void shell_print(const std::string& text);
bool overlay_visible();

}  // namespace sn2
