#include "symbols.h"

#include <cstddef>
#include <iostream>
#include <string>

int main() {
    std::size_t count = 0;
    const sn2::SymbolEntry* table = sn2::symbol_table(&count);
    if (table == nullptr || count < 20) {
        std::cerr << "symbol table is incomplete\n";
        return 1;
    }
    const std::string text = sn2::symbols_describe();
    if (text.find("ImGui::Render") == std::string::npos) {
        std::cerr << "symbol description is missing ImGui::Render\n";
        return 2;
    }
    if (sn2::resolve_symbol("missing.symbol") != nullptr) {
        std::cerr << "unknown symbol resolved\n";
        return 3;
    }
    std::cout << "symbols_smoke ok (" << count << " symbols)\n";
    return 0;
}
