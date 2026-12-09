#include <windows.h>
#include <dwmapi.h>

extern "C" __declspec(dllexport) HRESULT WINAPI
DwmIsCompositionEnabled(BOOL* enabled) {
    if (enabled != nullptr) {
        *enabled = TRUE;
    }
    return S_OK;
}

extern "C" __declspec(dllexport) HRESULT WINAPI
DwmSetWindowAttribute(HWND window, DWORD attribute, LPCVOID value, DWORD size) {
    (void)window;
    (void)attribute;
    (void)value;
    (void)size;
    return S_OK;
}

extern "C" __declspec(dllexport) HRESULT WINAPI DwmFlush(void) {
    return S_OK;
}

extern "C" __declspec(dllexport) HRESULT WINAPI
DwmGetCompositionTimingInfo(HWND window, DWM_TIMING_INFO* info) {
    (void)window;
    if (info != nullptr) {
        ZeroMemory(info, sizeof(*info));
    }
    return S_OK;
}
