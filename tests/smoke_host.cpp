#include <windows.h>
#include <shellapi.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>

namespace {

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

bool contains(const std::string& text, const std::string& needle) {
    return text.find(needle) != std::string::npos;
}

}  // namespace

int main() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv == nullptr || argc < 2) {
        std::cerr << "usage: smoke_host <loader.dll>\n";
        if (argv != nullptr) {
            LocalFree(argv);
        }
        return 2;
    }

    const std::filesystem::path loader(argv[1]);
    LocalFree(argv);
    const std::filesystem::path log =
        loader.parent_path() / "logs" / "loader.log";
    std::error_code ec;
    std::filesystem::remove(log, ec);

    HMODULE module = LoadLibraryW(loader.c_str());
    if (module == nullptr) {
        std::cerr << "LoadLibrary failed: " << GetLastError() << "\n";
        return 3;
    }

    using WaitReadyFn = int (*)(unsigned);
    const auto wait_ready = reinterpret_cast<WaitReadyFn>(
        GetProcAddress(module, "Sn2Loader_WaitReady"));
    if (wait_ready != nullptr) {
        if (wait_ready(5000) == 0) {
            std::cerr << "loader did not become ready\n";
        }
    } else {
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    std::string text;
    for (int i = 0; i < 50; ++i) {
        text = read_file(log);
        if (contains(text, "loader ready")) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    const char* needles[] = {
        "loader starting",
        "base plugin loaded",
        "hello plugin loaded",
        "registered command 'hello'",
        "loader ready",
        "2 plugin(s)",
    };

    bool ok = true;
    for (const char* needle : needles) {
        if (!contains(text, needle)) {
            std::cerr << "missing log line: " << needle << "\n";
            ok = false;
        }
    }
    // hello declares a dependency on base, so base must be initialized first.
    const std::size_t base_pos = text.find("base plugin loaded");
    const std::size_t hello_pos = text.find("hello plugin loaded");
    if (base_pos == std::string::npos || hello_pos == std::string::npos ||
        base_pos > hello_pos) {
        std::cerr << "dependency order is wrong (base must load before hello)\n";
        ok = false;
    }
    if (!ok) {
        std::cerr << "--- loader.log ---\n" << text << "\n------------------\n";
    }

    FreeLibrary(module);
    return ok ? 0 : 1;
}
