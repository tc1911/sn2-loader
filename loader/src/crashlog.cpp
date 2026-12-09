#include "crashlog.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <cwchar>

#include "hook_manager.h"
#include "log.h"
#include "symbols.h"

namespace sn2 {
namespace {

wchar_t g_directory[MAX_PATH] = L".";

void module_for_address(uintptr_t address, wchar_t* name, std::size_t name_size,
                        unsigned long long* offset) {
    *offset = 0;
    name[0] = L'\0';
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(address), &module) ||
        module == nullptr) {
        return;
    }
    wchar_t path[MAX_PATH] = {0};
    const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
    if (length == 0) {
        return;
    }
    const wchar_t* base = path;
    for (DWORD i = 0; i < length; ++i) {
        if (path[i] == L'\\' || path[i] == L'/') {
            base = path + i + 1;
        }
    }
    wcsncpy(name, base, name_size - 1);
    name[name_size - 1] = L'\0';
    *offset = address - reinterpret_cast<uintptr_t>(module);
}

void append_text(const char* text) {
    if (text == nullptr || text[0] == '\0') {
        return;
    }
    wchar_t path[MAX_PATH];
    std::swprintf(path, MAX_PATH, L"%s\\crash.txt", g_directory);
    HANDLE file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    DWORD written = 0;
    WriteFile(file, text, static_cast<DWORD>(std::strlen(text)), &written, nullptr);
    CloseHandle(file);
}

void append_stack(const char* title) {
    char body[8192];
    int used = std::snprintf(body, sizeof(body), "%s\n", title != nullptr ? title : "stack");
    void* frames[48] = {};
    const USHORT count = CaptureStackBackTrace(0, 48, frames, nullptr);
    for (USHORT i = 0; i < count && used < static_cast<int>(sizeof(body)) - 160; ++i) {
        const auto pc = reinterpret_cast<uintptr_t>(frames[i]);
        wchar_t module[64] = {0};
        unsigned long long offset = 0;
        module_for_address(pc, module, 64, &offset);
        char narrow[64] = {0};
        WideCharToMultiByte(CP_UTF8, 0, module, -1, narrow, 64, nullptr, nullptr);
        used += std::snprintf(body + used, sizeof(body) - used,
                              "  #%u %s+0x%llX\n", i,
                              narrow[0] != '\0' ? narrow : "?", offset);
    }
    append_text(body);
}

LONG CALLBACK veh_handler(EXCEPTION_POINTERS* info) {
    if (info == nullptr || info->ExceptionRecord == nullptr) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const DWORD code = info->ExceptionRecord->ExceptionCode;
    // Skip C++ exceptions (0xE06D7363): they are handled by the game.
    if (code == 0xE06D7363u) {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    const auto fault = reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress);
    char body[8192];
    int used = std::snprintf(body, sizeof(body),
                             "fatal exception 0x%08lX at %p\n", code,
                             reinterpret_cast<void*>(fault));
    void* frames[48] = {};
    const USHORT count = CaptureStackBackTrace(0, 48, frames, nullptr);
    for (USHORT i = 0; i < count && used < static_cast<int>(sizeof(body)) - 160; ++i) {
        const auto pc = reinterpret_cast<uintptr_t>(frames[i]);
        wchar_t module[64] = {0};
        unsigned long long offset = 0;
        module_for_address(pc, module, 64, &offset);
        char narrow[64] = {0};
        WideCharToMultiByte(CP_UTF8, 0, module, -1, narrow, 64, nullptr, nullptr);
        used += std::snprintf(body + used, sizeof(body) - used,
                              "  #%u %s+0x%llX (%p)\n", i,
                              narrow[0] != '\0' ? narrow : "?", offset,
                              reinterpret_cast<void*>(pc));
    }

    wchar_t path[MAX_PATH];
    std::swprintf(path, MAX_PATH, L"%s\\crash.txt", g_directory);
    HANDLE file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(file, body, static_cast<DWORD>(used), &written, nullptr);
        CloseHandle(file);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

void crashlog_set_directory(const wchar_t* directory) {
    if (directory == nullptr) {
        return;
    }
    wcsncpy(g_directory, directory, MAX_PATH - 1);
    g_directory[MAX_PATH - 1] = L'\0';
}

void crashlog_install() {
    AddVectoredExceptionHandler(1, &veh_handler);  // first: the game's crash reporter may swallow it later
}

void crashlog_append(const char* text) {
    append_text(text);
}

void crashlog_append_stack(const char* title) {
    append_stack(title);
}

namespace {

using AssertFailedVF = void (*)(const char* expression, const char* file, int line,
                                const wchar_t* format, char* args);

AssertFailedVF g_originalAssertFailed = nullptr;

void detourAssertFailed(const char* expression, const char* file, int line,
                        const wchar_t* format, char* args) {
    char message[1024];
    char narrow[512] = {0};
    if (format != nullptr) {
        WideCharToMultiByte(CP_UTF8, 0, format, -1, narrow, sizeof(narrow), nullptr,
                            nullptr);
    }
    std::snprintf(message, sizeof(message), "assert: %s (%s:%d) fmt='%s'\n",
                  expression != nullptr ? expression : "?",
                  file != nullptr ? file : "?", line, narrow);
    append_text(message);
    append_stack("assert stack");
    if (g_originalAssertFailed != nullptr) {
        g_originalAssertFailed(expression, file, line, format, args);
    }
}

}  // namespace

void crashlog_hook_asserts() {
    void* target = resolve_symbol("FDebug::AssertFailedV");
    if (target == nullptr) {
        log_write(LogLevel::Warn, "", "cannot resolve FDebug::AssertFailedV");
        return;
    }
    std::string error;
    if (!hook_install("FDebug::AssertFailedV", target,
                      reinterpret_cast<void*>(&detourAssertFailed),
                      reinterpret_cast<void**>(&g_originalAssertFailed), &error)) {
        log_write(LogLevel::Warn, "", "assert hook: " + error);
    } else {
        log_write(LogLevel::Info, "", "assert logger installed");
    }
}

}  // namespace sn2
