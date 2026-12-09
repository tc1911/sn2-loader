#pragma once

#include <cstdint>

namespace sn2 {

struct ImVec2 {
    float x;
    float y;
};

using ImU32 = std::uint32_t;
using ImDrawFlags = int;

// Only the head of ImGuiIO is read; DisplaySize has followed the two flag
// integers since ImGui 1.60.
struct ImGuiIOHead {
    int ConfigFlags;
    int BackendFlags;
    ImVec2 DisplaySize;
};

inline ImU32 rgba(int r, int g, int b, int a = 255) {
    return (static_cast<ImU32>(a) << 24) | (static_cast<ImU32>(b) << 16) |
           (static_cast<ImU32>(g) << 8) | static_cast<ImU32>(r);
}

using FnGetForegroundDrawList = void* (*)();
using FnGetIO = ImGuiIOHead* (*)();
using FnAddRect = void (*)(void* self, const ImVec2& min, const ImVec2& max,
                           ImU32 col, float rounding, ImDrawFlags flags,
                           float thickness);
using FnAddRectFilled = void (*)(void* self, const ImVec2& min, const ImVec2& max,
                                 ImU32 col, float rounding, ImDrawFlags flags);
using FnAddText = void (*)(void* self, const ImVec2& pos, ImU32 col,
                           const char* begin, const char* end);

}  // namespace sn2
