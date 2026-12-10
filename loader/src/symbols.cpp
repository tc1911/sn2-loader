#include "symbols.h"

#include "engine_offsets.h"

#include <windows.h>

#include <cstring>
#include <sstream>

namespace sn2 {
namespace {

const SymbolEntry kSymbols[] = {
    {"ImGui::NewFrame", rva::ImGui_NewFrame},
    {"ImGui::Render", rva::ImGui_Render},
    {"ImGui::GetForegroundDrawList", rva::ImGui_GetForegroundDrawList},
    {"ImGui::GetIO", rva::ImGui_GetIO},
    {"ImDrawList::AddLine", rva::ImDrawList_AddLine},
    {"ImDrawList::AddCircle", rva::ImDrawList_AddCircle},
    {"ImDrawList::AddCircleFilled", rva::ImDrawList_AddCircleFilled},
    {"ImDrawList::AddRect", rva::ImDrawList_AddRect},
    {"ImDrawList::AddRectFilled", rva::ImDrawList_AddRectFilled},
    {"ImDrawList::AddTriangleFilled", rva::ImDrawList_AddTriangleFilled},
    {"ImDrawList::AddPolyline", rva::ImDrawList_AddPolyline},
    {"ImDrawList::AddConvexPolyFilled", rva::ImDrawList_AddConvexPolyFilled},
    {"ImDrawList::AddText", rva::ImDrawList_AddText},
    {"ImDrawList::PathArcTo", rva::ImDrawList_PathArcTo},
    {"UGameViewportClient::Tick", rva::UGameViewportClient_Tick},
    {"UWorld::Tick", rva::UWorld_Tick},
    {"GEngine", rva::GEngine},
    {"GWorld", rva::GWorld},
    {"GIsRequestingExit", rva::GIsRequestingExit},
    {"GUObjectArray", rva::GUObjectArray},
    {"UGameplayStatics::GetPlayerPawn", rva::GameplayStatics_GetPlayerPawn},
    {"UGameplayStatics::GetPlayerCharacter", rva::GameplayStatics_GetPlayerCharacter},
    {"UGameplayStatics::GetAllActorsOfClass", rva::GameplayStatics_GetAllActorsOfClass},
    {"UGameplayStatics::ProjectWorldToScreen", rva::GameplayStatics_ProjectWorldToScreen},
    {"AActor::GetActorLocation", rva::Actor_GetActorLocation},
    {"AActor::GetActorForwardVector", rva::Actor_GetActorForwardVector},
    {"APawn::GetPawnViewLocation", rva::Pawn_GetPawnViewLocation},
    {"APlayerController::GetLocalPlayer", rva::PlayerController_GetLocalPlayer},
    {"GetFirstLocalPlayerController", rva::GetFirstLocalPlayerController},
    {"StaticLoadClass", rva::StaticLoadClass},
    {"UEngine::SetClientTravel", rva::UEngine_SetClientTravel},
    {"USN2LocalPlayer::GetGameLoginOptions", rva::USN2LocalPlayer_GetGameLoginOptions},
    {"USN2Statics::GetLocalPlayer", rva::USN2Statics_GetLocalPlayer},
    {"UNetDriver::StaticClass", rva::UNetDriver_StaticClass},
    {"UIpNetDriver::StaticClass", rva::IpNetDriver_StaticClass},
    {"UUWEVoiceChatWorldSubsystem::Tick", rva::UWEVoiceChatWorldSubsystem_Tick},
    {"UWorld::Listen", rva::UWorld_Listen},
    {"UWorld::InternalGetNetMode", rva::UWorld_InternalGetNetMode},
    {"USN2AssetRegistry::GetAllCraftingRecipes", rva::USN2AssetRegistry_GetAllCraftingRecipes},
    {"UObject::GetPathName", rva::UObjectBaseUtility_GetPathName},
    {"FMemory::Free", rva::FMemory_Free},
    {"FSoftObjectPath::GetAssetName", rva::FSoftObjectPath_GetAssetName},
    {"StaticConstructObject_Internal", rva::StaticConstructObject_Internal},
    {"FMemory::Malloc", rva::FMemory_Malloc},
    {"FName::FName", rva::FName_ctor},
    {"FText::FromString", rva::FText_FromString},
    {"UUWECrafterComponent::StartCrafting", rva::StartCrafting},
    {"FDebug::AssertFailedV", rva::FDebug_AssertFailedV},
    // ?Initialize@USN2RecipesListViewModel@@QEAAXPEAVUObject@@@Z (0.2.0.2)
    {"USN2RecipesListViewModel::Initialize", 0x07B39F20},
    {"USN2RecipesListViewModel::InitializeFiltered", 0x07B3A850},
    {"UUWECraftingStatics::IsRecipeUnlockedForPlayer", 0x069D37B0},
    {"USN2RecipesListViewModel::InitializeWithOverrideInventories", 0x07B3AC60},
};

std::uintptr_t module_base() {
    return reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
}

std::uintptr_t image_size(std::uintptr_t base) {
    if (base == 0) {
        return 0;
    }
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return 0;
    }
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
        base + static_cast<std::uintptr_t>(dos->e_lfanew));
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return 0;
    }
    return nt->OptionalHeader.SizeOfImage;
}

}  // namespace

const SymbolEntry* symbol_table(std::size_t* count) {
    if (count != nullptr) {
        *count = sizeof(kSymbols) / sizeof(kSymbols[0]);
    }
    return kSymbols;
}

void* resolve_symbol(const std::string& name) {
    const std::uintptr_t base = module_base();
    const std::uintptr_t size = image_size(base);
    if (base == 0 || size == 0) {
        return nullptr;
    }
    std::size_t count = 0;
    const SymbolEntry* entries = symbol_table(&count);
    for (std::size_t i = 0; i < count; ++i) {
        if (name == entries[i].name) {
            if (entries[i].rva >= size) {
                return nullptr;
            }
            return reinterpret_cast<void*>(base + entries[i].rva);
        }
    }
    return nullptr;
}

std::string symbols_lookup_text(const std::string& name) {
    void* address = resolve_symbol(name);
    if (address == nullptr) {
        return name + ": not found";
    }
    std::ostringstream out;
    out << name << " = 0x" << std::hex
        << reinterpret_cast<std::uintptr_t>(address);
    return out.str();
}

std::string symbols_describe() {
    const std::uintptr_t base = module_base();
    const std::uintptr_t size = image_size(base);
    std::ostringstream out;
    out << "symbols: " << (size != 0 ? "available" : "unavailable")
        << " build=" << rva::kBuild << " base=0x" << std::hex << base
        << " size=0x" << size;
    std::size_t count = 0;
    const SymbolEntry* entries = symbol_table(&count);
    for (std::size_t i = 0; i < count; ++i) {
        out << "\n  " << entries[i].name << " +0x" << std::hex
            << entries[i].rva;
    }
    return out.str();
}

}  // namespace sn2
