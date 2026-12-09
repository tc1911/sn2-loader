#include "clipboard.h"

#include <windows.h>

namespace sn2 {
namespace {

bool openClipboardRetry() {
    for (int attempt = 0; attempt < 8; ++attempt) {
        if (OpenClipboard(nullptr)) {
            return true;
        }
        Sleep(1);
    }
    return false;
}

}  // namespace

std::string readClipboardText() {
    const bool has_unicode = IsClipboardFormatAvailable(CF_UNICODETEXT) != 0;
    const bool has_ansi = IsClipboardFormatAvailable(CF_TEXT) != 0;
    if (!has_unicode && !has_ansi) {
        return {};
    }
    if (!openClipboardRetry()) {
        return {};
    }
    std::string result;
    HANDLE handle = GetClipboardData(has_unicode ? CF_UNICODETEXT : CF_TEXT);
    if (handle != nullptr && !has_unicode) {
        const auto* ansi = static_cast<const char*>(GlobalLock(handle));
        if (ansi != nullptr) {
            result = ansi;
            GlobalUnlock(handle);
        }
    } else if (handle != nullptr) {
        const auto* wide = static_cast<const wchar_t*>(GlobalLock(handle));
        if (wide != nullptr) {
            const int size = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0,
                                                 nullptr, nullptr);
            if (size > 1) {
                std::string utf8(static_cast<std::size_t>(size - 1), '\0');
                WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8.data(), size - 1,
                                    nullptr, nullptr);
                result = std::move(utf8);
            }
            GlobalUnlock(handle);
        }
    }
    CloseClipboard();
    return result;
}

bool writeClipboardText(const std::string& text) {
    if (text.empty()) {
        return false;
    }
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                                         static_cast<int>(text.size()), nullptr, 0);
    if (size <= 0) {
        return false;
    }
    const std::size_t bytes = (static_cast<std::size_t>(size) + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (memory == nullptr) {
        return false;
    }
    auto* wide = static_cast<wchar_t*>(GlobalLock(memory));
    if (wide == nullptr) {
        GlobalFree(memory);
        return false;
    }
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                        wide, size);
    wide[size] = L'\0';
    GlobalUnlock(memory);

    if (!openClipboardRetry()) {
        GlobalFree(memory);
        return false;
    }
    EmptyClipboard();
    if (SetClipboardData(CF_UNICODETEXT, memory) == nullptr) {
        GlobalFree(memory);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
}

}  // namespace sn2
