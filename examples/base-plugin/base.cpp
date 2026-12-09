#include <sn2/sn2.h>

namespace {

const Sn2Api* g_api = nullptr;

void command_base(int argc, const char* const* argv, void* user) {
    (void)argc;
    (void)argv;
    (void)user;
    if (g_api != nullptr && g_api->print != nullptr) {
        g_api->print("base command executed");
    }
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
    api->log(SN2_LOG_INFO, "base plugin loaded");
    if (api->register_command("base", "base plugin command", &command_base,
                              nullptr) != 0) {
        return 3;
    }
    return 0;
}
