#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace sn2 {

struct SymbolEntry {
    const char* name;
    std::uintptr_t rva;
};

const SymbolEntry* symbol_table(std::size_t* count);
void* resolve_symbol(const std::string& name);
std::string symbols_describe();
std::string symbols_lookup_text(const std::string& name);

}  // namespace sn2
