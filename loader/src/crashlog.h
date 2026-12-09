#pragma once

namespace sn2 {

// Installs a vectored handler that records fatal exceptions (access violation,
// stack/heap corruption) with a module-attributed stack, because the game's own
// crash reporter swallows the process before we can inspect it.
void crashlog_install();
void crashlog_hook_asserts();
void crashlog_append(const char* text);
void crashlog_append_stack(const char* title);
void crashlog_set_directory(const wchar_t* directory);

}  // namespace sn2
