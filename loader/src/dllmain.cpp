#include <windows.h>

#include "loader.h"
#include "overlay.h"

namespace {

HANDLE g_ready_event = nullptr;

DWORD WINAPI loader_thread(LPVOID parameter) {
    sn2::run_loader(parameter, g_ready_event);
    return 0;
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(instance);
        g_ready_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        HANDLE thread =
            CreateThread(nullptr, 0, &loader_thread, instance, 0, nullptr);
        if (thread != nullptr) {
            CloseHandle(thread);
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        if (reserved != nullptr) {
            sn2::shutdown_loader();
        } else {
            // Process exit holds the loader lock; disabling MinHook here would
            // suspend threads and deadlock. Just stop drawing; the OS reclaims.
            sn2::overlay_prepare_exit();
        }
        if (g_ready_event != nullptr) {
            CloseHandle(g_ready_event);
            g_ready_event = nullptr;
        }
    }
    return TRUE;
}

extern "C" __declspec(dllexport) int Sn2Loader_WaitReady(unsigned timeout_ms) {
    if (g_ready_event == nullptr) {
        return 0;
    }
    const DWORD result = WaitForSingleObject(g_ready_event, timeout_ms);
    return result == WAIT_OBJECT_0 ? 1 : 0;
}
