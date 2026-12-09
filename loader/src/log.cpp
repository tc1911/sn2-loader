#include "log.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <system_error>

#ifndef SN2_LOADER_VERSION
#define SN2_LOADER_VERSION "0.1.0-dev"
#endif

namespace sn2 {
namespace {

constexpr std::uintmax_t kMaxLogSize = 8ull * 1024ull * 1024ull;

std::mutex g_mutex;
std::ofstream g_file;
std::filesystem::path g_path;
LogLevel g_level = LogLevel::Info;

void rotate_locked() {
    g_file.close();
    std::error_code ec;
    const std::filesystem::path old_path = g_path.parent_path() / "loader.log.old";
    std::filesystem::remove(old_path, ec);
    std::filesystem::rename(g_path, old_path, ec);
}

}  // namespace

const char* log_level_name(LogLevel level) {
    switch (level) {
        case LogLevel::Trace:
            return "TRACE";
        case LogLevel::Debug:
            return "DEBUG";
        case LogLevel::Info:
            return "INFO";
        case LogLevel::Warn:
            return "WARN";
        case LogLevel::Error:
            return "ERROR";
    }
    return "INFO";
}

bool log_init(const std::filesystem::path& log_dir) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file.is_open()) {
        g_file.close();
    }

    std::error_code ec;
    std::filesystem::create_directories(log_dir, ec);
    ec.clear();
    if (!std::filesystem::is_directory(log_dir, ec)) {
        return false;
    }

    g_path = log_dir / "loader.log";
    std::error_code size_ec;
    const std::uintmax_t size = std::filesystem::file_size(g_path, size_ec);
    if (!size_ec && size > kMaxLogSize) {
        rotate_locked();
    }

    g_file.open(g_path, std::ios::out | std::ios::app | std::ios::binary);
    if (!g_file.is_open()) {
        return false;
    }

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char header[256];
    std::snprintf(header, sizeof(header),
                  "[%04u-%02u-%02u %02u:%02u:%02u.%03u] [INFO ] [loader] "
                  "SN2Loader %s\n",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
                  st.wSecond, st.wMilliseconds, SN2_LOADER_VERSION);
    g_file << header;
    g_file.flush();
    return true;
}

void log_shutdown() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file.is_open()) {
        g_file.flush();
        g_file.close();
    }
}

void log_write(LogLevel level, const std::string& plugin,
               const std::string& message) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_file.is_open() || level < g_level) {
        return;
    }

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char prefix[256];
    std::snprintf(prefix, sizeof(prefix),
                  "[%04u-%02u-%02u %02u:%02u:%02u.%03u] [%-5s] [%s] ",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
                  st.wSecond, st.wMilliseconds, log_level_name(level),
                  plugin.empty() ? "loader" : plugin.c_str());
    g_file << prefix << message << '\n';
    g_file.flush();

    const std::streampos pos = g_file.tellp();
    if (pos != std::streampos(-1) &&
        static_cast<std::streamoff>(pos) > static_cast<std::streamoff>(kMaxLogSize)) {
        rotate_locked();
        g_file.open(g_path, std::ios::out | std::ios::app | std::ios::binary);
    }
}

void log_set_level(LogLevel level) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_level = level;
}

LogLevel log_level() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_level;
}

}  // namespace sn2
