#pragma once

#include <string>

namespace sn2 {

// Win32 clipboard helpers with a short retry loop: another process (or the
// game itself) may hold the clipboard for a few milliseconds.
std::string readClipboardText();
bool writeClipboardText(const std::string& text);

}  // namespace sn2
