#include "overlay.h"

#include "clipboard.h"
#include "commands.h"
#include "engine_offsets.h"
#include "hook_manager.h"
#include "imgui_abi.h"
#include "log.h"
#include "shell.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <exception>
#include <mutex>
#include <string>
#include <vector>

namespace sn2 {
namespace {

using RenderFn = void (*)();

std::atomic<bool> g_enabled{false};
std::atomic<bool> g_visible{false};
bool g_console_enabled = true;
bool g_hook_installed = false;
void* g_render_target = nullptr;
RenderFn g_original_render = nullptr;

HWND g_hwnd = nullptr;
WNDPROC g_original_wndproc = nullptr;
bool g_subclassed = false;
int g_toggle_vk = VK_OEM_3;

FnGetForegroundDrawList g_get_draw_list = nullptr;
FnGetIO g_get_io = nullptr;
FnAddRect g_add_rect = nullptr;
FnAddRectFilled g_add_rect_filled = nullptr;
FnAddText g_add_text = nullptr;
bool g_first_frame = true;
// Set once the game proves it sends WM_CHAR; until then keydown fallback runs.
bool g_char_events = false;

std::recursive_mutex g_shell_mutex;

struct DrawCallback {
    std::string plugin;
    Sn2DrawFn fn = nullptr;
    void* user = nullptr;
    int slow_frames = 0;
    std::chrono::steady_clock::time_point last_warning{};
};

std::mutex g_draw_mutex;
std::vector<DrawCallback> g_draw_callbacks;

// A draw callback that stalls the render thread is the most common way a mod
// makes the game feel broken. Warn once, then drop the plugin after many
// offending frames.
constexpr auto kSlowDraw = std::chrono::milliseconds(8);
constexpr int kSlowDrawLimit = 60;

Shell& shell() {
    static Shell instance([](const std::string& line) {
        return commands_execute(line);
    });
    return instance;
}

int key_from_name(const std::string& name) {
    if (name == "~" || name == "`") {
        return VK_OEM_3;
    }
    std::string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (lower == "f1") return VK_F1;
    if (lower == "f2") return VK_F2;
    if (lower == "f3") return VK_F3;
    if (lower == "f4") return VK_F4;
    if (lower == "f5") return VK_F5;
    if (lower == "f6") return VK_F6;
    if (lower == "f7") return VK_F7;
    if (lower == "f8") return VK_F8;
    if (lower == "f9") return VK_F9;
    if (lower == "f10") return VK_F10;
    if (lower == "f11") return VK_F11;
    if (lower == "f12") return VK_F12;
    if (lower.size() == 1) {
        const unsigned char c = static_cast<unsigned char>(lower[0]);
        if (std::isalnum(c)) {
            return std::toupper(c);
        }
    }
    return VK_OEM_3;
}

std::size_t image_size(HMODULE module) {
    if (module == nullptr) {
        return 0;
    }
    const auto* base = reinterpret_cast<const unsigned char*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return 0;
    }
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return 0;
    }
    return nt->OptionalHeader.SizeOfImage;
}

template <typename T>
T resolve(HMODULE module, std::uintptr_t rva) {
    return reinterpret_cast<T>(reinterpret_cast<unsigned char*>(module) + rva);
}

void set_visible(bool visible) {
    g_visible.store(visible, std::memory_order_relaxed);
}

void toggle_visible() {
    set_visible(!g_visible.load(std::memory_order_relaxed));
}

void feed(char c) {
    std::lock_guard<std::recursive_mutex> lock(g_shell_mutex);
    shell().feed(c);
}

void submit() {
    std::lock_guard<std::recursive_mutex> lock(g_shell_mutex);
    if (!shell().input().empty()) {
        log_write(LogLevel::Debug, "", "shell: " + shell().input());
    }
    shell().submit();
}

void history_previous() {
    std::lock_guard<std::recursive_mutex> lock(g_shell_mutex);
    shell().history_previous();
}

void history_next() {
    std::lock_guard<std::recursive_mutex> lock(g_shell_mutex);
    shell().history_next();
}

bool recentlyHandled(unsigned long& last_tick) {
    const unsigned long now = GetTickCount();
    if (last_tick != 0 && now - last_tick < 100) {
        return true;
    }
    last_tick = now;
    return false;
}

void pasteClipboard() {
    static unsigned long last_tick = 0;
    if (recentlyHandled(last_tick)) {
        return;
    }
    const std::string text = readClipboardText();
    log_write(LogLevel::Debug, "",
              "paste: unicode=" +
                  std::to_string(IsClipboardFormatAvailable(CF_UNICODETEXT) ? 1 : 0) +
                  " ansi=" + std::to_string(IsClipboardFormatAvailable(CF_TEXT) ? 1 : 0) +
                  " bytes=" + std::to_string(text.size()));
    if (text.empty()) {
        return;
    }
    std::lock_guard<std::recursive_mutex> lock(g_shell_mutex);
    shell().insert(text);
}

void copyFromShell() {
    static unsigned long last_tick = 0;
    if (recentlyHandled(last_tick)) {
        return;
    }
    std::string payload;
    {
        std::lock_guard<std::recursive_mutex> lock(g_shell_mutex);
        payload = shell().input();
        if (payload.empty()) {
            // Nothing typed: copy what the console shows.
            const std::vector<std::string> lines = shell().visible(200);
            for (std::size_t i = 0; i < lines.size(); ++i) {
                if (i != 0) {
                    payload += "\r\n";
                }
                payload += lines[i];
            }
        }
    }
    if (!payload.empty()) {
        const bool ok = writeClipboardText(payload);
        log_write(LogLevel::Debug, "",
                  "copy: bytes=" + std::to_string(payload.size()) +
                      (ok ? " ok" : " failed"));
    }
}

void draw() {
    void* draw_list = g_get_draw_list != nullptr ? g_get_draw_list() : nullptr;
    if (draw_list == nullptr) {
        return;
    }

    ImGuiIOHead* io = g_get_io != nullptr ? g_get_io() : nullptr;

    {
        std::vector<std::size_t> indices;
        {
            std::lock_guard<std::mutex> lock(g_draw_mutex);
            indices.reserve(g_draw_callbacks.size());
            for (std::size_t i = 0; i < g_draw_callbacks.size(); ++i) {
                indices.push_back(i);
            }
        }
        for (std::size_t index : indices) {
            DrawCallback callback;
            {
                std::lock_guard<std::mutex> lock(g_draw_mutex);
                if (index >= g_draw_callbacks.size()) {
                    continue;
                }
                callback = g_draw_callbacks[index];
            }

            const auto started = std::chrono::steady_clock::now();
            try {
                callback.fn(draw_list, io, callback.user);
            } catch (const std::exception& exception) {
                log_write(LogLevel::Error, callback.plugin,
                          std::string("draw callback threw: ") + exception.what());
            } catch (...) {
                log_write(LogLevel::Error, callback.plugin,
                          "draw callback threw an unknown exception");
            }
            const auto elapsed = std::chrono::steady_clock::now() - started;

            std::lock_guard<std::mutex> lock(g_draw_mutex);
            if (index >= g_draw_callbacks.size()) {
                continue;
            }
            DrawCallback& entry = g_draw_callbacks[index];
            if (entry.fn != callback.fn || entry.user != callback.user) {
                continue;
            }
            if (elapsed <= kSlowDraw) {
                continue;
            }

            ++entry.slow_frames;
            const auto now = std::chrono::steady_clock::now();
            if (entry.last_warning.time_since_epoch().count() == 0 ||
                now - entry.last_warning > std::chrono::seconds(5)) {
                entry.last_warning = now;
                const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
                log_write(LogLevel::Warn, entry.plugin,
                          "draw callback took " + std::to_string(ms) +
                              " ms (" + std::to_string(entry.slow_frames) + "/" +
                              std::to_string(kSlowDrawLimit) + " slow frames)");
            }
            if (entry.slow_frames >= kSlowDrawLimit) {
                log_write(LogLevel::Error, entry.plugin,
                          "draw callback is too slow; unregistering it");
                g_draw_callbacks.erase(g_draw_callbacks.begin() +
                                       static_cast<std::ptrdiff_t>(index));
            }
        }
    }

    if (!g_visible.load(std::memory_order_relaxed) || !g_console_enabled) {
        return;
    }
    if (g_add_text == nullptr || g_add_rect_filled == nullptr) {
        return;
    }

    float display_width = 1280.0f;
    float display_height = 720.0f;
    if (io != nullptr && io->DisplaySize.x > 1.0f && io->DisplaySize.y > 1.0f) {
        display_width = io->DisplaySize.x;
        display_height = io->DisplaySize.y;
    }

    float font_size = 16.0f;
    auto* shared =
        *reinterpret_cast<float**>(static_cast<char*>(draw_list) + 0x38);
    if (shared != nullptr) {
        const float size = *reinterpret_cast<float*>(
            reinterpret_cast<char*>(shared) + 0x20);
        if (size > 1.0f && size < 128.0f) {
            font_size = size;
        }
    }

    const float padding = font_size * 0.6f;
    const float line_height = font_size + 4.0f;
    const float panel_x = 32.0f;
    const float panel_y = 32.0f;
    const float panel_width = std::min(display_width - 64.0f, 1000.0f);
    const float panel_height = std::min(display_height - 64.0f, 560.0f);
    if (panel_width < 200.0f || panel_height < 120.0f) {
        return;
    }

    const int max_lines = static_cast<int>(
        (panel_height - padding * 2.0f - line_height) / line_height);
    if (max_lines < 1) {
        return;
    }

    std::vector<std::string> lines;
    std::string input;
    {
        std::lock_guard<std::recursive_mutex> lock(g_shell_mutex);
        lines = shell().visible(static_cast<std::size_t>(max_lines));
        input = shell().input();
    }

    const ImVec2 top_left{panel_x, panel_y};
    const ImVec2 bottom_right{panel_x + panel_width, panel_y + panel_height};
    g_add_rect_filled(draw_list, top_left, bottom_right, rgba(0, 0, 0, 210),
                      0.0f, 0);
    if (g_add_rect != nullptr) {
        g_add_rect(draw_list, top_left, bottom_right, rgba(120, 180, 255, 255),
                   0.0f, 0, 1.0f);
    }

    float y = panel_y + padding;
    for (const std::string& line : lines) {
        g_add_text(draw_list, ImVec2{panel_x + padding, y},
                   rgba(230, 230, 230), line.c_str(), nullptr);
        y += line_height;
    }

    const std::string prompt = "> " + input + "_";
    g_add_text(draw_list,
               ImVec2{panel_x + padding, panel_y + panel_height - padding - line_height},
               rgba(255, 220, 120), prompt.c_str(), nullptr);
    if (g_add_text != nullptr) {
        g_add_text(draw_list,
                   ImVec2{panel_x + panel_width - padding - font_size * 20.0f,
                          panel_y + panel_height - padding - line_height},
                   rgba(140, 140, 140),
                   "Ctrl+C copy  Ctrl+V paste  Enter run", nullptr);
    }

    if (g_first_frame) {
        g_first_frame = false;
        log_write(LogLevel::Info, "", "overlay first frame drawn");
    }
}

LRESULT CALLBACK overlay_wndproc(HWND hwnd, UINT msg, WPARAM wparam,
                                 LPARAM lparam) {
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
        if (static_cast<int>(wparam) == g_toggle_vk) {
            toggle_visible();
            return 0;
        }
        if (g_visible.load(std::memory_order_relaxed)) {
            const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0 ||
                              (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
            const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0 ||
                               (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
            if (ctrl && (wparam == 'V' || wparam == 'v')) {
                pasteClipboard();
                return 0;
            }
            if (ctrl && (wparam == 'C' || wparam == 'c')) {
                copyFromShell();
                return 0;
            }
            if (shift && wparam == VK_INSERT) {
                pasteClipboard();
                return 0;
            }
            switch (wparam) {
                case VK_RETURN:
                    submit();
                    return 0;
                case VK_ESCAPE:
                    set_visible(false);
                    return 0;
                case VK_UP:
                    history_previous();
                    return 0;
                case VK_DOWN:
                    history_next();
                    return 0;
                case VK_BACK:
                    feed('\b');
                    return 0;
                default:
                    // Games often pump input through Raw Input and never call
                    // TranslateMessage, so no WM_CHAR follows the keydown.
                    // Unless the window has proven otherwise, translate here.
                    if (!g_char_events) {
                        char text[8] = {0};
                        BYTE keyboard[256];
                        if (GetKeyboardState(keyboard)) {
                            const int count = ToUnicode(
                                static_cast<UINT>(wparam),
                                static_cast<UINT>(lparam), keyboard,
                                reinterpret_cast<wchar_t*>(text), 4, 0);
                            for (int i = 0; i < count; ++i) {
                                const unsigned char c =
                                    static_cast<unsigned char>(text[i]);
                                if (c >= 32 && c < 127) {
                                    feed(static_cast<char>(c));
                                }
                            }
                        }
                    }
                    return 0;
            }
        }
    }

    if (msg == WM_CHAR && g_visible.load(std::memory_order_relaxed)) {
        g_char_events = true;
        const wchar_t wc = static_cast<wchar_t>(wparam);
        // The keydown already toggled the shell; its WM_CHAR must not land in
        // the input line.
        if (g_toggle_vk == VK_OEM_3 && (wc == L'`' || wc == L'~')) {
            return 0;
        }
        if (wc == 0x16) {  // Ctrl+V
            pasteClipboard();
            return 0;
        }
        if (wc == 0x03) {  // Ctrl+C
            copyFromShell();
            return 0;
        }
        if (wc == L'\b') {
            feed('\b');
            return 0;
        }
        if (wc == L'\r' || wc == L'\n') {
            return 0;
        }
        if (wc >= 32 && wc < 127) {
            feed(static_cast<char>(wc));
        }
        return 0;
    }

    if (g_original_wndproc != nullptr) {
        return CallWindowProcW(g_original_wndproc, hwnd, msg, wparam, lparam);
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

void detach_subclass() {
    if (!g_subclassed) {
        return;
    }
    if (g_hwnd != nullptr && IsWindow(g_hwnd) &&
        reinterpret_cast<WNDPROC>(GetWindowLongPtrW(g_hwnd, GWLP_WNDPROC)) ==
            &overlay_wndproc) {
        SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC,
                          reinterpret_cast<LONG_PTR>(g_original_wndproc));
    }
    g_subclassed = false;
    g_original_wndproc = nullptr;
    g_hwnd = nullptr;
}

struct WindowSearch {
    HWND best = nullptr;
    long best_area = 0;
};

BOOL CALLBACK find_window_proc(HWND hwnd, LPARAM param) {
    auto* search = reinterpret_cast<WindowSearch*>(param);
    DWORD process_id = 0;
    GetWindowThreadProcessId(hwnd, &process_id);
    if (process_id != GetCurrentProcessId() || !IsWindowVisible(hwnd)) {
        return TRUE;
    }
    RECT rect{};
    if (!GetClientRect(hwnd, &rect)) {
        return TRUE;
    }
    const long width = rect.right - rect.left;
    const long height = rect.bottom - rect.top;
    if (width < 320 || height < 240) {
        return TRUE;
    }
    wchar_t class_name[128] = {0};
    GetClassNameW(hwnd, class_name, 128);
    const bool unreal = wcsstr(class_name, L"Unreal") != nullptr;
    const long area = width * height;
    if (search->best == nullptr ||
        (unreal && search->best_area < 0) ||
        (!unreal && search->best_area >= 0 && area > search->best_area)) {
        search->best = hwnd;
        search->best_area = unreal ? -area : area;
    }
    return TRUE;
}

// The engine's main window, independent of what Windows currently reports as
// foreground. GetForegroundWindow is unreliable under Proton and during
// fullscreen transitions, and picking the wrong window means keys never reach
// the console.
HWND gameWindow() {
    WindowSearch search;
    EnumWindows(&find_window_proc, reinterpret_cast<LPARAM>(&search));
    return search.best;
}

void ensure_subclass() {
    HWND target = gameWindow();
    if (target == nullptr) {
        return;
    }

    // The engine can swap or re-create its window (fullscreen transitions,
    // level loads) and may install its own WndProc again. Re-attach whenever
    // the window we hooked is gone or no longer ours.
    if (g_subclassed && g_hwnd == target &&
        reinterpret_cast<WNDPROC>(GetWindowLongPtrW(target, GWLP_WNDPROC)) ==
            &overlay_wndproc) {
        return;
    }
    detach_subclass();

    g_hwnd = target;
    SetLastError(0);
    const LONG_PTR previous = SetWindowLongPtrW(
        target, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&overlay_wndproc));
    if (previous == 0 && GetLastError() != 0) {
        log_write(LogLevel::Warn, "", "overlay: cannot subclass game window");
        g_hwnd = nullptr;
        return;
    }

    g_original_wndproc = reinterpret_cast<WNDPROC>(previous);
    g_subclassed = true;
    wchar_t title[128] = {0};
    GetWindowTextW(target, title, 128);
    wchar_t class_name[128] = {0};
    GetClassNameW(target, class_name, 128);
    char title_utf8[256] = {0};
    char class_utf8[256] = {0};
    WideCharToMultiByte(CP_UTF8, 0, title, -1, title_utf8, 256, nullptr, nullptr);
    WideCharToMultiByte(CP_UTF8, 0, class_name, -1, class_utf8, 256, nullptr, nullptr);
    log_write(LogLevel::Info, "", std::string("overlay: console input attached to \"") +
                                    title_utf8 + "\" [" + class_utf8 + "]");
}

void poll_toggle() {
    static bool was_down = false;
    if (g_hwnd == nullptr || GetForegroundWindow() != g_hwnd) {
        was_down = false;
        return;
    }
    const bool down = (GetAsyncKeyState(g_toggle_vk) & 0x8000) != 0;
    if (down && !was_down) {
        toggle_visible();
    }
    was_down = down;
}

void detour_render() {
    if (g_enabled.load(std::memory_order_relaxed)) {
        try {
            if (g_console_enabled) {
                ensure_subclass();
                if (!g_subclassed) {
                    poll_toggle();
                }
            }
            draw();
        } catch (...) {
            log_write(LogLevel::Error, "", "overlay: exception while drawing");
        }
    }
    if (g_original_render != nullptr) {
        g_original_render();
    }
}

}  // namespace

bool overlay_init(const LoaderConfig& config, std::string* error) {
    if (g_enabled.load(std::memory_order_relaxed)) {
        return true;
    }
    g_console_enabled = config.console_enabled;
    if (!g_console_enabled) {
        log_write(LogLevel::Info, "",
                  "overlay: console disabled, plugin drawing remains active");
    }

    g_toggle_vk = key_from_name(config.console_key);

    HMODULE module = GetModuleHandleW(nullptr);
    const std::size_t size = image_size(module);
    if (module == nullptr || size == 0) {
        if (error != nullptr) {
            *error = "cannot inspect the game image";
        }
        return false;
    }

    constexpr auto& kRenderPrologue = rva::kPrologue_ImGui_Render;
    if (rva::ImGui_Render + sizeof(kRenderPrologue) > size) {
        if (error != nullptr) {
            *error = "unsupported game build (ImGui::Render rva outside image)";
        }
        return false;
    }

    const auto* target =
        reinterpret_cast<const unsigned char*>(module) + rva::ImGui_Render;
    if (std::memcmp(target, kRenderPrologue, sizeof(kRenderPrologue)) != 0) {
        if (error != nullptr) {
            *error = "unsupported game build (ImGui::Render prologue mismatch, "
                     "table built for " + std::string(rva::kBuild) + ")";
        }
        return false;
    }
    if (target[0] == 0xE9 || target[0] == 0xEB) {
        if (error != nullptr) {
            *error = "ImGui::Render is already hooked by another mod";
        }
        return false;
    }
    log_write(LogLevel::Info, "",
              "overlay: ImGui::Render at " +
                  std::to_string(reinterpret_cast<std::uintptr_t>(target)));

    g_get_draw_list =
        resolve<FnGetForegroundDrawList>(module, rva::ImGui_GetForegroundDrawList);
    g_get_io = resolve<FnGetIO>(module, rva::ImGui_GetIO);
    g_add_rect = resolve<FnAddRect>(module, rva::ImDrawList_AddRect);
    g_add_rect_filled =
        resolve<FnAddRectFilled>(module, rva::ImDrawList_AddRectFilled);
    g_add_text = resolve<FnAddText>(module, rva::ImDrawList_AddText);

    g_render_target = const_cast<unsigned char*>(target);
    void* original = nullptr;
    std::string hook_error;
    if (!hook_create("ImGui::Render", g_render_target,
                     reinterpret_cast<void*>(&detour_render), &original,
                     &hook_error)) {
        if (error != nullptr) {
            *error = "hook ImGui::Render: " + hook_error;
        }
        return false;
    }
    g_original_render = reinterpret_cast<RenderFn>(original);
    if (!hook_enable(g_render_target, &hook_error)) {
        hook_remove(g_render_target, nullptr);
        g_original_render = nullptr;
        if (error != nullptr) {
            *error = "enable ImGui::Render: " + hook_error;
        }
        return false;
    }
    g_hook_installed = true;
    g_enabled.store(true, std::memory_order_relaxed);
    if (g_console_enabled) {
        log_write(LogLevel::Info, "",
                  "overlay: ready, press '" + config.console_key +
                      "' to open the console");
    } else {
        log_write(LogLevel::Info, "", "overlay: ready (console disabled)");
    }
    return true;
}

void overlay_shutdown() {
    g_enabled.store(false, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(g_draw_mutex);
        g_draw_callbacks.clear();
    }

    bool hook_removed = true;
    if (g_hook_installed && g_render_target != nullptr) {
        std::string error;
        hook_removed = hook_remove(g_render_target, &error);
        if (!hook_removed) {
            log_write(LogLevel::Warn, "", "overlay: " + error);
        }
        g_hook_installed = false;
        g_render_target = nullptr;
    }

    detach_subclass();

    if (hook_removed) {
        g_original_render = nullptr;
    }
}

void overlay_prepare_exit() {
    g_enabled.store(false, std::memory_order_relaxed);
    g_visible.store(false, std::memory_order_relaxed);
}

bool overlay_register_draw(const std::string& plugin, Sn2DrawFn fn, void* user,
                           std::string* error) {
    if (fn == nullptr) {
        if (error) {
            *error = "draw callback must not be null";
        }
        return false;
    }
    if (!g_enabled.load(std::memory_order_relaxed)) {
        if (error) {
            *error = "overlay is not active";
        }
        return false;
    }
    std::lock_guard<std::mutex> lock(g_draw_mutex);
    for (const DrawCallback& callback : g_draw_callbacks) {
        if (callback.plugin == plugin && callback.fn == fn &&
            callback.user == user) {
            return true;
        }
    }
    g_draw_callbacks.push_back({plugin, fn, user});
    return true;
}

std::size_t overlay_remove_draw_plugin(const std::string& plugin) {
    std::lock_guard<std::mutex> lock(g_draw_mutex);
    std::size_t removed = 0;
    for (std::size_t i = 0; i < g_draw_callbacks.size();) {
        if (g_draw_callbacks[i].plugin == plugin) {
            g_draw_callbacks.erase(g_draw_callbacks.begin() +
                                   static_cast<std::ptrdiff_t>(i));
            ++removed;
        } else {
            ++i;
        }
    }
    return removed;
}

void shell_print(const std::string& text) {
    if (text.empty()) {
        return;
    }
    std::lock_guard<std::recursive_mutex> lock(g_shell_mutex);
    shell().print(text);
}

bool overlay_visible() {
    return g_visible.load(std::memory_order_relaxed);
}

}  // namespace sn2
