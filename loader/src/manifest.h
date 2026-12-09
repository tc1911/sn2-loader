#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace sn2 {

struct PluginRequirement {
    std::string id;
    std::string min_version;
};

struct Manifest {
    std::string id;
    std::string name;
    std::string version;
    std::string compiler;
    std::string crt;
    std::string arch;
    std::string entry;
    std::string dll;
    std::string sha256;
    std::vector<PluginRequirement> requires_plugins;
    uint32_t abi = 0;
    bool enabled = true;
};

bool parse_manifest(std::string_view text, Manifest& out, std::string& error);

// Compares dotted numeric versions ("1.2.3"). Missing components count as 0.
// Returns <0, 0, >0 like strcmp. Non-numeric input compares as 0.
int compare_versions(const std::string& left, const std::string& right);

}  // namespace sn2
