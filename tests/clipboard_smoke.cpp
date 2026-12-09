#include "clipboard.h"

#include <iostream>
#include <string>

int main() {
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
