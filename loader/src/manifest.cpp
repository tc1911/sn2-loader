#include "manifest.h"

#include "json.h"
#include "sn2/sn2.h"

#include <cmath>
#include <set>
#include <string>

namespace sn2 {
namespace {

bool is_ascii_digit(char c) {
    return c >= '0' && c <= '9';
}

bool is_ascii_lower(char c) {
    return c >= 'a' && c <= 'z';
}

bool is_ascii_alpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool is_valid_id(std::string_view value) {
    if (value.empty() || value.size() > 64) {
        return false;
    }
    if (!is_ascii_lower(value[0]) && !is_ascii_digit(value[0])) {
        return false;
    }
    for (std::size_t i = 1; i < value.size(); ++i) {
        const char c = value[i];
        if (!is_ascii_lower(c) && !is_ascii_digit(c) && c != '_' && c != '-') {
            return false;
        }
    }
    return true;
}

bool is_valid_entry(std::string_view value) {
    if (value.empty() || value.size() > 128) {
        return false;
    }
    if (!is_ascii_alpha(value[0]) && value[0] != '_') {
        return false;
    }
    for (std::size_t i = 1; i < value.size(); ++i) {
        const char c = value[i];
        if (!is_ascii_alpha(c) && !is_ascii_digit(c) && c != '_') {
            return false;
        }
    }
    return true;
}

bool is_valid_dll(std::string_view value) {
    if (value.empty() || value.size() > 255) {
        return false;
    }
    if (value.find('/') != std::string_view::npos ||
        value.find('\\') != std::string_view::npos ||
        value.find(':') != std::string_view::npos) {
        return false;
    }
    if (value == "." || value == "..") {
        return false;
    }
    for (const unsigned char c : value) {
        if (c < 0x20 || c == 0x7F) {
            return false;
        }
    }
    if (value.size() < 4) {
        return false;
    }
    std::string lower(value);
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return lower.substr(lower.size() - 4) == ".dll";
}

bool is_valid_text(std::string_view value, std::size_t max_len) {
    if (value.empty() || value.size() > max_len) {
        return false;
    }
    for (const unsigned char c : value) {
        if (c < 0x20 || c == 0x7F) {
            return false;
        }
    }
    return true;
}

bool required_string(const Json& root, const char* key, std::string& out,
                     std::string& error) {
    const Json* value = root.find(key);
    if (value == nullptr || value->type() != Json::Type::String) {
        error = std::string("missing or invalid '") + key + "'";
        return false;
    }
    out = value->as_string();
    return true;
}

}  // namespace

bool parse_manifest(std::string_view text, Manifest& out, std::string& error) {
    error.clear();
    out = Manifest{};

    Json root;
    std::string json_error;
    if (!parse_json(text, root, json_error)) {
        error = "mod.json: " + json_error;
        return false;
    }
    if (root.type() != Json::Type::Object) {
        error = "mod.json: root must be an object";
        return false;
    }

    static const std::set<std::string> kAllowed = {
        "id",       "name",     "version", "abi",  "compiler",
        "crt",      "arch",     "entry",   "dll",  "enabled",
        "sha256",   "requires",
    };
    for (const auto& [key, value] : root.as_object()) {
        (void)value;
        if (kAllowed.find(key) == kAllowed.end()) {
            error = "mod.json: unknown field '" + key + "'";
            return false;
        }
    }

    if (!required_string(root, "id", out.id, error)) {
        return false;
    }
    if (!is_valid_id(out.id)) {
        error = "mod.json: invalid 'id'";
        return false;
    }

    if (!required_string(root, "version", out.version, error)) {
        return false;
    }
    if (!is_valid_text(out.version, 64)) {
        error = "mod.json: invalid 'version'";
        return false;
    }

    const Json* abi = root.find("abi");
    if (abi == nullptr || abi->type() != Json::Type::Number) {
        error = "mod.json: missing or invalid 'abi'";
        return false;
    }
    const double abi_value = abi->as_number(-1.0);
    if (!(abi_value >= 1.0 && abi_value <= 4294967295.0) ||
        std::floor(abi_value) != abi_value) {
        error = "mod.json: invalid 'abi'";
        return false;
    }
    out.abi = static_cast<uint32_t>(abi_value);
    if (out.abi != SN2_ABI_VERSION) {
        error = "mod.json: unsupported abi " + std::to_string(out.abi);
        return false;
    }

    if (!required_string(root, "compiler", out.compiler, error)) {
        return false;
    }
    if (out.compiler != "mingw-w64") {
        error = "mod.json: unsupported compiler '" + out.compiler + "'";
        return false;
    }

    if (!required_string(root, "crt", out.crt, error)) {
        return false;
    }
    if (out.crt != "ucrt") {
        error = "mod.json: unsupported crt '" + out.crt + "'";
        return false;
    }

    if (!required_string(root, "arch", out.arch, error)) {
        return false;
    }
    if (out.arch != "x64") {
        error = "mod.json: unsupported arch '" + out.arch + "'";
        return false;
    }

    out.name = out.id;
    if (const Json* name = root.find("name"); name != nullptr) {
        if (name->type() != Json::Type::String ||
            !is_valid_text(name->as_string(), 128)) {
            error = "mod.json: invalid 'name'";
            return false;
        }
        out.name = name->as_string();
    }

    out.entry = "SN2_PluginEntry";
    if (const Json* entry = root.find("entry"); entry != nullptr) {
        if (entry->type() != Json::Type::String ||
            !is_valid_entry(entry->as_string())) {
            error = "mod.json: invalid 'entry'";
            return false;
        }
        out.entry = entry->as_string();
    }

    out.dll = out.id + ".dll";
    if (const Json* dll = root.find("dll"); dll != nullptr) {
        if (dll->type() != Json::Type::String ||
            !is_valid_dll(dll->as_string())) {
            error = "mod.json: invalid 'dll'";
            return false;
        }
        out.dll = dll->as_string();
    }

    if (const Json* enabled = root.find("enabled"); enabled != nullptr) {
        if (enabled->type() != Json::Type::Bool) {
            error = "mod.json: invalid 'enabled'";
            return false;
        }
        out.enabled = enabled->as_bool();
    }

    if (const Json* sha = root.find("sha256"); sha != nullptr) {
        if (sha->type() != Json::Type::String) {
            error = "mod.json: invalid 'sha256'";
            return false;
        }
        std::string value = sha->as_string();
        if (value.size() != 64) {
            error = "mod.json: 'sha256' must be 64 hex digits";
            return false;
        }
        for (char& c : value) {
            if (c >= 'A' && c <= 'F') {
                c = static_cast<char>(c - 'A' + 'a');
            }
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
                error = "mod.json: 'sha256' must be 64 hex digits";
                return false;
            }
        }
        out.sha256 = value;
    }

    const Json* requires_value = root.find("requires");
    if (requires_value != nullptr) {
        if (requires_value->type() != Json::Type::Array) {
            error = "mod.json: invalid 'requires'";
            return false;
        }
        for (const Json& entry : requires_value->as_array()) {
            if (entry.type() != Json::Type::Object) {
                error = "mod.json: 'requires' entries must be objects";
                return false;
            }
            PluginRequirement requirement;
            const Json* id = entry.find("id");
            if (id == nullptr || id->type() != Json::Type::String ||
                !is_valid_id(id->as_string())) {
                error = "mod.json: 'requires' entry needs a valid 'id'";
                return false;
            }
            requirement.id = id->as_string();
            for (const auto& [key, ignored] : entry.as_object()) {
                (void)ignored;
                if (key != "id" && key != "min_version") {
                    error = "mod.json: unknown 'requires' field '" + key + "'";
                    return false;
                }
            }
            if (const Json* min = entry.find("min_version"); min != nullptr) {
                if (min->type() != Json::Type::String ||
                    !is_valid_text(min->as_string(), 64)) {
                    error = "mod.json: invalid 'requires.min_version'";
                    return false;
                }
                requirement.min_version = min->as_string();
            }
            out.requires_plugins.push_back(std::move(requirement));
        }
    }

    return true;
}

int compare_versions(const std::string& left, const std::string& right) {
    std::size_t li = 0;
    std::size_t ri = 0;
    for (;;) {
        long lv = 0;
        long rv = 0;
        bool lmissing = false;
        bool rmissing = false;

        if (li < left.size()) {
            while (li < left.size() && left[li] >= '0' && left[li] <= '9') {
                lv = lv * 10 + (left[li] - '0');
                if (lv > 100000000L) {
                    lv = 100000000L;
                }
                ++li;
            }
            ++li;  // skip the separator
        } else {
            lmissing = true;
        }

        if (ri < right.size()) {
            while (ri < right.size() && right[ri] >= '0' && right[ri] <= '9') {
                rv = rv * 10 + (right[ri] - '0');
                if (rv > 100000000L) {
                    rv = 100000000L;
                }
                ++ri;
            }
            ++ri;
        } else {
            rmissing = true;
        }

        if (lv != rv) {
            return lv < rv ? -1 : 1;
        }
        if (lmissing && rmissing) {
            return 0;
        }
    }
}

}  // namespace sn2
