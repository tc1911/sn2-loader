#include "plugin_loader.h"

#include "events.h"
#include "hook_manager.h"
#include "loader.h"
#include "log.h"
#include "overlay.h"
#include "paths.h"
#include "sha256.h"

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <vector>

namespace sn2 {
namespace {

struct Candidate {
    Manifest manifest;
    std::filesystem::path directory;
    std::filesystem::path dll;
};

bool read_text_file(const std::filesystem::path& path, std::string& out,
                    std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "cannot open " + path_to_utf8(path);
        return false;
    }
    std::string data((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    if (in.bad()) {
        error = "cannot read " + path_to_utf8(path);
        return false;
    }
    out = std::move(data);
    return true;
}

bool is_x64_pe(const std::filesystem::path& path, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "cannot open " + path_to_utf8(path);
        return false;
    }

    IMAGE_DOS_HEADER dos{};
    in.read(reinterpret_cast<char*>(&dos), sizeof(dos));
    if (!in || dos.e_magic != IMAGE_DOS_SIGNATURE) {
        error = "invalid DOS header";
        return false;
    }

    in.seekg(dos.e_lfanew, std::ios::beg);
    DWORD signature = 0;
    in.read(reinterpret_cast<char*>(&signature), sizeof(signature));
    if (!in || signature != IMAGE_NT_SIGNATURE) {
        error = "invalid NT signature";
        return false;
    }

    IMAGE_FILE_HEADER header{};
    in.read(reinterpret_cast<char*>(&header), sizeof(header));
    if (!in) {
        error = "truncated PE header";
        return false;
    }
    if (header.Machine != IMAGE_FILE_MACHINE_AMD64) {
        error = "not an x64 DLL";
        return false;
    }
    return true;
}

bool is_inside_directory(const std::filesystem::path& file,
                         const std::filesystem::path& directory) {
    std::error_code ec;
    const std::filesystem::path canonical_dir =
        std::filesystem::weakly_canonical(directory, ec);
    if (ec) {
        return false;
    }
    const std::filesystem::path canonical_file =
        std::filesystem::weakly_canonical(file, ec);
    if (ec) {
        return false;
    }
    return canonical_file.parent_path() == canonical_dir;
}

// Collects every directory under mods/ that carries a mod.json and validates
// the manifest, the DLL and (when recorded) its SHA-256.
std::vector<Candidate> collect_candidates(const std::filesystem::path& mods_dir) {
    std::vector<Candidate> candidates;
    std::error_code ec;
    if (!std::filesystem::is_directory(mods_dir, ec)) {
        log_write(LogLevel::Warn, "",
                  "mods directory not found: " + path_to_utf8(mods_dir));
        return candidates;
    }

    std::vector<std::filesystem::path> directories;
    for (const auto& entry : std::filesystem::directory_iterator(mods_dir, ec)) {
        if (ec) {
            break;
        }
        std::error_code entry_ec;
        if (!entry.is_directory(entry_ec)) {
            continue;
        }
        const std::string name = path_to_utf8(entry.path().filename());
        if (!name.empty() && name[0] == '.') {
            continue;
        }
        directories.push_back(entry.path());
    }
    if (ec) {
        log_write(LogLevel::Error, "",
                  "cannot enumerate mods directory: " + ec.message());
    }

    std::sort(directories.begin(), directories.end(),
              [](const std::filesystem::path& left,
                 const std::filesystem::path& right) {
                  return path_to_utf8(left.filename()) <
                         path_to_utf8(right.filename());
              });

    for (const auto& directory : directories) {
        const std::string directory_name = path_to_utf8(directory.filename());

        std::string text;
        std::string read_error;
        if (!read_text_file(directory / "mod.json", text, read_error)) {
            log_write(LogLevel::Error, "", directory_name + ": " + read_error);
            continue;
        }

        Manifest manifest;
        std::string parse_error;
        if (!parse_manifest(text, manifest, parse_error)) {
            log_write(LogLevel::Error, "", directory_name + ": " + parse_error);
            continue;
        }
        if (!manifest.enabled) {
            log_write(LogLevel::Info, manifest.id, "plugin disabled");
            continue;
        }

        const std::filesystem::path dll = directory / path_from_utf8(manifest.dll);
        std::error_code file_ec;
        if (!std::filesystem::is_regular_file(dll, file_ec)) {
            log_write(LogLevel::Error, manifest.id,
                      "DLL not found: " + path_to_utf8(dll));
            continue;
        }
        if (!is_inside_directory(dll, directory)) {
            log_write(LogLevel::Error, manifest.id,
                      "DLL path escapes plugin directory");
            continue;
        }

        std::string pe_error;
        if (!is_x64_pe(dll, pe_error)) {
            log_write(LogLevel::Error, manifest.id,
                      "invalid plugin DLL: " + pe_error);
            continue;
        }

        if (!manifest.sha256.empty()) {
            std::string digest;
            if (!sha256_file(dll.string(), digest)) {
                log_write(LogLevel::Error, manifest.id,
                          "cannot hash plugin DLL");
                continue;
            }
            if (digest != manifest.sha256) {
                log_write(LogLevel::Error, manifest.id,
                          "sha256 mismatch (expected " + manifest.sha256 +
                              ", got " + digest + ")");
                continue;
            }
        }

        Candidate candidate;
        candidate.manifest = std::move(manifest);
        candidate.directory = directory;
        candidate.dll = dll;
        candidates.push_back(std::move(candidate));
    }
    return candidates;
}

// True when the dependency is present, enabled and new enough.
bool dependency_satisfied(const Candidate& dependency,
                          const PluginRequirement& requirement) {
    if (requirement.min_version.empty()) {
        return true;
    }
    return compare_versions(dependency.manifest.version,
                            requirement.min_version) >= 0;
}

// Orders candidates so dependencies load first. Cycles and missing
// dependencies drop the offending plugin (and only that one).
std::vector<std::size_t> resolve_order(const std::vector<Candidate>& candidates) {
    const std::size_t count = candidates.size();
    std::map<std::string, std::size_t> by_id;
    std::vector<bool> rejected(count, false);
    std::vector<std::string> reject_reason(count);

    for (std::size_t i = 0; i < count; ++i) {
        const auto [it, inserted] = by_id.emplace(candidates[i].manifest.id, i);
        if (!inserted) {
            rejected[i] = true;
            reject_reason[i] = "duplicate plugin id";
            log_write(LogLevel::Error, candidates[i].manifest.id,
                      "duplicate id, skipping " +
                          path_to_utf8(candidates[i].directory.filename()));
        }
    }

    for (std::size_t i = 0; i < count; ++i) {
        if (rejected[i]) {
            continue;
        }
        for (const PluginRequirement& requirement :
             candidates[i].manifest.requires_plugins) {
            const auto it = by_id.find(requirement.id);
            if (it == by_id.end() || rejected[it->second]) {
                rejected[i] = true;
                reject_reason[i] = "missing dependency '" + requirement.id + "'";
                break;
            }
            if (!dependency_satisfied(candidates[it->second], requirement)) {
                rejected[i] = true;
                reject_reason[i] = "dependency '" + requirement.id +
                                   "' is older than " + requirement.min_version;
                break;
            }
        }
        if (rejected[i]) {
            log_write(LogLevel::Error, candidates[i].manifest.id,
                      reject_reason[i] + "; plugin skipped");
        }
    }

    std::vector<int> state(count, 0);  // 0=unvisited, 1=visiting, 2=done
    std::vector<std::size_t> order;
    std::vector<std::size_t> stack;

    // Iterative DFS so a deep dependency chain cannot overflow the stack.
    for (std::size_t root = 0; root < count; ++root) {
        if (state[root] != 0 || rejected[root]) {
            continue;
        }
        stack.push_back(root);
        while (!stack.empty()) {
            const std::size_t index = stack.back();
            if (state[index] == 2) {
                stack.pop_back();
                continue;
            }
            if (state[index] == 0) {
                state[index] = 1;
                bool pushed = false;
                for (const PluginRequirement& requirement :
                     candidates[index].manifest.requires_plugins) {
                    const auto it = by_id.find(requirement.id);
                    if (it == by_id.end() || rejected[it->second]) {
                        continue;
                    }
                    const std::size_t dep = it->second;
                    if (state[dep] == 1) {
                        rejected[index] = true;
                        reject_reason[index] = "dependency cycle";
                        log_write(LogLevel::Error, candidates[index].manifest.id,
                                  "dependency cycle via '" + requirement.id +
                                      "'; plugin skipped");
                        break;
                    }
                    if (state[dep] == 0) {
                        stack.push_back(dep);
                        pushed = true;
                    }
                }
                if (pushed || rejected[index]) {
                    continue;
                }
            }
            state[index] = 2;
            order.push_back(index);
            stack.pop_back();
        }
    }

    return order;
}

}  // namespace

std::vector<LoadedPlugin> load_plugins(const std::filesystem::path& mods_dir,
                                       const Sn2Api& api) {
    std::vector<Candidate> candidates = collect_candidates(mods_dir);
    std::vector<LoadedPlugin> loaded;
    if (candidates.empty()) {
        log_write(LogLevel::Info, "", "no loadable plugins found");
        return loaded;
    }

    const std::vector<std::size_t> order = resolve_order(candidates);

    std::vector<bool> failed(candidates.size(), false);
    std::map<std::string, std::size_t> by_id;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        by_id.emplace(candidates[i].manifest.id, i);
    }

    for (std::size_t index : order) {
        Candidate& candidate = candidates[index];
        bool dependency_failed = false;
        for (const PluginRequirement& requirement :
             candidate.manifest.requires_plugins) {
            const auto it = by_id.find(requirement.id);
            if (it != by_id.end() && failed[it->second]) {
                dependency_failed = true;
                log_write(LogLevel::Error, candidate.manifest.id,
                          "skipped: dependency '" + requirement.id + "' failed");
                break;
            }
        }
        if (dependency_failed) {
            failed[index] = true;
            continue;
        }

        log_write(LogLevel::Info, candidate.manifest.id,
                  "loading from " + path_to_utf8(candidate.dll));

        const DWORD flags =
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS;
        HMODULE module = LoadLibraryExW(candidate.dll.c_str(), nullptr, flags);
        if (!module && GetLastError() == ERROR_INVALID_PARAMETER) {
            module = LoadLibraryW(candidate.dll.c_str());
        }
        if (!module) {
            log_write(LogLevel::Error, candidate.manifest.id,
                      "LoadLibrary failed, error " +
                          std::to_string(static_cast<unsigned long>(GetLastError())));
            failed[index] = true;
            continue;
        }

        FARPROC proc = GetProcAddress(module, candidate.manifest.entry.c_str());
        if (!proc) {
            log_write(LogLevel::Error, candidate.manifest.id,
                      "entry point not found: " + candidate.manifest.entry);
            FreeLibrary(module);
            failed[index] = true;
            continue;
        }

        const auto entry = reinterpret_cast<Sn2PluginEntryFn>(proc);
        int result = -1;
        set_current_plugin(candidate.manifest.id);
        try {
            result = entry(&api);
        } catch (const std::exception& exception) {
            log_write(LogLevel::Error, candidate.manifest.id,
                      std::string("plugin threw: ") + exception.what());
            result = -1;
        } catch (...) {
            log_write(LogLevel::Error, candidate.manifest.id,
                      "plugin threw an unknown exception");
            result = -1;
        }
        set_current_plugin("");

        if (result != 0) {
            log_write(LogLevel::Error, candidate.manifest.id,
                      "entry returned " + std::to_string(result));
            remove_commands_for_plugin(candidate.manifest.id);
            events::remove_plugin(candidate.manifest.id);
            const std::size_t draw_count =
                overlay_remove_draw_plugin(candidate.manifest.id);
            std::string hook_error;
            if (!hooks_remove_plugin(candidate.manifest.id, &hook_error)) {
                log_write(LogLevel::Error, candidate.manifest.id,
                          "cannot remove plugin hooks: " + hook_error);
            }
            if (draw_count > 0) {
                log_write(LogLevel::Warn, candidate.manifest.id,
                          "removed " + std::to_string(draw_count) +
                              " draw callback(s)");
            }
            log_write(LogLevel::Warn, candidate.manifest.id,
                      "plugin failed to initialize; keeping DLL loaded");
            failed[index] = true;
            continue;
        }

        LoadedPlugin plugin;
        plugin.manifest = std::move(candidate.manifest);
        plugin.module = module;
        plugin.directory = std::move(candidate.directory);
        log_write(LogLevel::Info, plugin.manifest.id, "loaded");
        loaded.push_back(std::move(plugin));
    }

    std::size_t failed_count = 0;
    for (bool value : failed) {
        if (value) {
            ++failed_count;
        }
    }
    log_write(LogLevel::Info, "",
              "plugin scan complete: " + std::to_string(loaded.size()) +
                  " loaded, " + std::to_string(failed_count) + " failed, " +
                  std::to_string(candidates.size() - order.size()) +
                  " rejected");
    return loaded;
}

}  // namespace sn2
