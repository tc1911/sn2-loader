#include <sn2/sn2.h>

#include <cstdio>

namespace {

const Sn2Api* g_api = nullptr;

void command_hello(int argc, const char* const* argv, void* user) {
    (void)user;
    if (g_api == nullptr || g_api->log == nullptr) {
        return;
    }
    char buffer[256];
    std::snprintf(buffer, sizeof(buffer),
                  "hello command executed (argc=%d)", argc);
    g_api->log(SN2_LOG_INFO, buffer);
    if (argc > 1 && argv != nullptr && argv[1] != nullptr) {
        std::snprintf(buffer, sizeof(buffer), "arg1=%s", argv[1]);
        g_api->log(SN2_LOG_INFO, buffer);
    }
}

void draw_noop(void* draw_list, void* io, void* user) {
    (void)draw_list;
    (void)io;
    (void)user;
}

}  // namespace

SN2_PLUGIN_ENTRY(api) {
    if (api == nullptr || api->struct_size < sizeof(Sn2Api) ||
        api->abi_version != SN2_ABI_VERSION) {
        return 1;
    }
    if (api->log == nullptr || api->register_command == nullptr) {
        return 2;
    }

    g_api = api;
    char version[128];
    std::snprintf(version, sizeof(version), "loader version %s",
                  api->loader_version != nullptr ? api->loader_version()
                                                 : "unknown");
    api->log(SN2_LOG_INFO, version);
    api->log(SN2_LOG_INFO, "hello plugin loaded");

    const int result = api->register_command(
        "hello", "print a greeting", &command_hello, nullptr);
    if (result != 0) {
        char message[128];
        std::snprintf(message, sizeof(message),
                      "register_command(hello) failed: %d", result);
        api->log(SN2_LOG_ERROR, message);
        return 3;
    }

    api->log(SN2_LOG_INFO, "hello plugin registered command 'hello'");
    if (api->register_draw != nullptr) {
        const int draw_result = api->register_draw(&draw_noop, nullptr);
        if (draw_result != 0) {
            api->log(SN2_LOG_WARN, "register_draw failed");
        }
    }
    if (api->print != nullptr) {
        api->print("hello plugin ready");
    }
    return 0;
}
