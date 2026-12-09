#include "hook_manager.h"
#include "loader.h"

#include <windows.h>

#include <cstdio>
#include <string>

namespace sn2 {
std::string g_test_plugin;
const std::string& current_plugin() {
    return g_test_plugin;
}
}  // namespace sn2

namespace {

int g_calls = 0;
using AddFn = int (*)(int, int);

__attribute__((noinline)) int add(int a, int b) {
    return a + b;
}

volatile AddFn g_add = &add;
AddFn g_original = nullptr;

int detour(int a, int b) {
    ++g_calls;
    return g_original(a, b) + 1;
}

int fail(const char* message, const std::string& error) {
    std::fprintf(stderr, "%s: %s\n", message, error.c_str());
    return 1;
}

}  // namespace

int main() {
    std::string error;
    if (!sn2::hooks_init(&error)) {
        return fail("hooks_init", error);
    }

    if (!sn2::hook_install("test_add", reinterpret_cast<void*>(&add),
                           reinterpret_cast<void*>(&detour),
                           reinterpret_cast<void**>(&g_original), &error)) {
        sn2::hooks_shutdown();
        return fail("hook_install", error);
    }
    if (g_original == nullptr || g_add(2, 3) != 6 || g_calls != 1) {
        std::fprintf(stderr, "detour did not run\n");
        sn2::hooks_shutdown();
        return 1;
    }
    if (sn2::hooks_list().size() != 1) {
        std::fprintf(stderr, "unexpected hook count\n");
        sn2::hooks_shutdown();
        return 1;
    }
    if (!sn2::hook_remove(reinterpret_cast<void*>(&add), &error)) {
        sn2::hooks_shutdown();
        return fail("hook_remove", error);
    }
    if (g_add(2, 3) != 5) {
        std::fprintf(stderr, "original was not restored\n");
        sn2::hooks_shutdown();
        return 1;
    }

    g_calls = 0;
    g_original = nullptr;
    if (!sn2::hook_create("test_add_created", reinterpret_cast<void*>(&add),
                          reinterpret_cast<void*>(&detour),
                          reinterpret_cast<void**>(&g_original), &error)) {
        sn2::hooks_shutdown();
        return fail("hook_create", error);
    }
    if (g_add(2, 3) != 5 || g_calls != 0) {
        std::fprintf(stderr, "created hook ran before enable\n");
        sn2::hooks_shutdown();
        return 1;
    }
    if (!sn2::hook_enable(reinterpret_cast<void*>(&add), &error)) {
        sn2::hooks_shutdown();
        return fail("hook_enable", error);
    }
    if (g_add(2, 3) != 6 || g_calls != 1) {
        std::fprintf(stderr, "enabled hook did not run\n");
        sn2::hooks_shutdown();
        return 1;
    }
    if (!sn2::hook_remove(reinterpret_cast<void*>(&add), &error)) {
        sn2::hooks_shutdown();
        return fail("hook_remove_created", error);
    }

    // A target in another module (or outside every image) must be refused.
    void* foreign = reinterpret_cast<void*>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "Sleep"));
    if (foreign != nullptr &&
        sn2::hook_install("test_foreign", foreign,
                          reinterpret_cast<void*>(&detour),
                          reinterpret_cast<void**>(&g_original), &error)) {
        std::fprintf(stderr, "hooked a target outside the main image\n");
        sn2::hooks_shutdown();
        return 1;
    }

    g_calls = 0;
    g_original = nullptr;
    sn2::g_test_plugin = "plugin-a";
    if (!sn2::hook_install("test_owned", reinterpret_cast<void*>(&add),
                           reinterpret_cast<void*>(&detour),
                           reinterpret_cast<void**>(&g_original), &error)) {
        sn2::hooks_shutdown();
        return fail("hook_install_owned", error);
    }
    sn2::g_test_plugin.clear();
    if (sn2::hook_remove(reinterpret_cast<void*>(&add), &error)) {
        std::fprintf(stderr, "removed another plugin's hook\n");
        sn2::hooks_shutdown();
        return 1;
    }
    sn2::g_test_plugin = "plugin-a";
    if (!sn2::hook_remove(reinterpret_cast<void*>(&add), &error)) {
        sn2::hooks_shutdown();
        return fail("hook_remove_owned", error);
    }
    sn2::g_test_plugin.clear();

    sn2::hooks_shutdown();
    std::puts("hook_smoke ok");
    return 0;
}
