#include "clipboard.h"

#include <iostream>
#include <string>

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--read") {
        const std::string value = sn2::readClipboardText();
        std::cout << "clipboard: '" << value << "'\n";
        return value.empty() ? 1 : 0;
    }
    const std::string text = "sn2 clipboard roundtrip 123";
    if (!sn2::writeClipboardText(text)) {
        std::cerr << "writeClipboardText failed\n";
        return 1;
    }
    const std::string read = sn2::readClipboardText();
    if (read != text) {
        std::cerr << "clipboard mismatch: '" << read << "'\n";
        return 2;
    }
    std::cout << "clipboard ok\n";
    return 0;
}
