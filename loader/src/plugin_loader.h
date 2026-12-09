#pragma once

#include "manifest.h"
#include "sn2/sn2.h"

#include <filesystem>
#include <vector>

namespace sn2 {

struct LoadedPlugin {
    Manifest manifest;
    void* module = nullptr;
    std::filesystem::path directory;
};

// Scans mods/, validates manifests and DLLs, orders plugins by their declared
// dependencies and loads them. The API is passed to every plugin entry point.
std::vector<LoadedPlugin> load_plugins(const std::filesystem::path& mods_dir,
                                       const Sn2Api& api);

}  // namespace sn2
