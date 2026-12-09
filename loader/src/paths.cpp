#include "paths.h"

#include <windows.h>

#include <system_error>

namespace sn2 {
namespace {

std::wstring get_module_path(HMODULE module) {
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(
            module, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            return {};
        }
        if (length < buffer.size()) {
            buffer.resize(length);
            return buffer;
        }
        buffer.resize(buffer.size() * 2);
    }
}

bool ensure_dir(const std::filesystem::path& path, const char* label,
                std::vector<std::string>& warnings) {
    std::error_code ec;
    if (std::filesystem::is_directory(path, ec)) {
        return true;
    }
    if (std::filesystem::exists(path, ec)) {
        warnings.push_back(std::string(label) +
                           " path exists but is not a directory: " +
                           path_to_utf8(path));
        return false;
    }
    std::filesystem::create_directories(path, ec);
    if (ec) {
        warnings.push_back(std::string("cannot create ") + label +
                           " directory " + path_to_utf8(path) + ": " +
                           ec.message());
        return false;
    }
    return true;
}

}  // namespace

std::string path_to_utf8(const std::filesystem::path& path) {
    const std::wstring wide = path.wstring();
    if (wide.empty()) {
        return {};
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(),
                                         static_cast<int>(wide.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (size <= 0) {
        return {};
    }
    std::string result(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(),
                        static_cast<int>(wide.size()), result.data(), size,
                        nullptr, nullptr);
    return result;
}

std::filesystem::path path_from_utf8(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                                         static_cast<int>(text.size()),
                                         nullptr, 0);
    if (size <= 0) {
        return {};
    }
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                        static_cast<int>(text.size()), wide.data(), size);
    return std::filesystem::path(wide);
}

bool init_paths(void* module, LoaderPaths& out, std::string& error,
                std::vector<std::string>& warnings) {
    error.clear();
    warnings.clear();
    out = LoaderPaths{};

    const std::wstring module_path = get_module_path(static_cast<HMODULE>(module));
    if (module_path.empty()) {
        error = "GetModuleFileNameW failed";
        return false;
    }

    out.base = std::filesystem::path(module_path).parent_path();
    if (out.base.empty()) {
        out.base = std::filesystem::current_path();
    }
    out.mods = out.base / L"mods";
    out.logs = out.base / L"logs";
    out.config = out.base / L"config";

    ensure_dir(out.mods, "mods", warnings);
    ensure_dir(out.config, "config", warnings);

    if (!ensure_dir(out.logs, "logs", warnings)) {
        wchar_t buffer[32768];
        const DWORD length =
            GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, 32768);
        if (length > 0 && length < 32768) {
            const std::filesystem::path fallback =
                std::filesystem::path(buffer) / L"SN2Loader" / L"logs";
            if (ensure_dir(fallback, "fallback logs", warnings)) {
                out.logs = fallback;
                warnings.push_back("using fallback log directory " +
                                   path_to_utf8(fallback));
            }
        }
    }

    std::error_code ec;
    if (!std::filesystem::is_directory(out.logs, ec)) {
        error = "cannot create a writable logs directory";
        return false;
    }
    return true;
}

}  // namespace sn2
