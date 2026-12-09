#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace sn2 {

struct LoaderPaths {
    std::filesystem::path base;
    std::filesystem::path mods;
    std::filesystem::path logs;
    std::filesystem::path config;
};

bool init_paths(void* module, LoaderPaths& out, std::string& error,
                std::vector<std::string>& warnings);
std::string path_to_utf8(const std::filesystem::path& path);
std::filesystem::path path_from_utf8(const std::string& text);

}  // namespace sn2
