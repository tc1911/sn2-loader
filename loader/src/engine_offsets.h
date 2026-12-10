// engine_offsets.h - GENERATED FILE, DO NOT EDIT.
//
// Produced by tools/gen_symbols.py from the PDB shipped with the game
// (Steam "experimental" branch). Re-run after a game update:
//
//     python tools/gen_symbols.py
//
// Every value is image-base relative (RVA). Add the module base from
// GetModuleHandleW(nullptr) to get an absolute address.
#pragma once

#include <cstdint>

namespace sn2::rva {

constexpr const char* kBuild = "335_TEST_RELEASE02DEV_CL-142521_B-138";
constexpr long kChangelist = 142521;

// --- ImGui / ImDrawList -------------------------------------------
constexpr std::uintptr_t ImGui_NewFrame = 0x06089110;
constexpr std::uintptr_t ImGui_Render = 0x06096D70;
constexpr std::uintptr_t ImGui_GetForegroundDrawList = 0x0606E0A0;
constexpr std::uintptr_t ImGui_GetIO = 0x0606E330;
constexpr std::uintptr_t ImDrawList_AddLine = 0x05FDF880;
constexpr std::uintptr_t ImDrawList_AddCircle = 0x05FDD100;
constexpr std::uintptr_t ImDrawList_AddCircleFilled = 0x05FDD1E0;
constexpr std::uintptr_t ImDrawList_AddRect = 0x05FE0E40;
constexpr std::uintptr_t ImDrawList_AddRectFilled = 0x05FE0F40;
constexpr std::uintptr_t ImDrawList_AddTriangleFilled = 0x05FE2A20;
constexpr std::uintptr_t ImDrawList_AddPolyline = 0x05FDFEF0;
constexpr std::uintptr_t ImDrawList_AddConvexPolyFilled = 0x05FDE160;
constexpr std::uintptr_t ImDrawList_AddText = 0x05FE13B0;
constexpr std::uintptr_t ImDrawList_PathArcTo = 0x0608EBC0;

// --- engine / game -------------------------------------------
constexpr std::uintptr_t UGameViewportClient_Tick = 0x046F7A50;
constexpr std::uintptr_t UWorld_Tick = 0x0487FC80;
constexpr std::uintptr_t GEngine = 0x0DC54ED8;
constexpr std::uintptr_t GWorld = 0x0DC51A08;
constexpr std::uintptr_t GIsRequestingExit = 0x0D9955A4;
constexpr std::uintptr_t GUObjectArray = 0x0DA89670;
constexpr std::uintptr_t GameplayStatics_GetPlayerPawn = 0x046D7DB0;
constexpr std::uintptr_t GameplayStatics_GetPlayerCharacter = 0x046D7890;
constexpr std::uintptr_t GameplayStatics_GetAllActorsOfClass = 0x046D4370;
constexpr std::uintptr_t GameplayStatics_ProjectWorldToScreen = 0x046ECE30;
constexpr std::uintptr_t Actor_GetActorLocation = 0x041A29C0;
constexpr std::uintptr_t Actor_GetActorForwardVector = 0x066FD840;
constexpr std::uintptr_t Pawn_GetPawnViewLocation = 0x04A69CF0;
constexpr std::uintptr_t PlayerController_GetLocalPlayer = 0x04B52890;
constexpr std::uintptr_t GetFirstLocalPlayerController = 0x04FC6970;
constexpr std::uintptr_t StaticLoadClass = 0x01878790;
constexpr std::uintptr_t UEngine_SetClientTravel = 0x04FEE230;
constexpr std::uintptr_t USN2LocalPlayer_GetGameLoginOptions = 0x07A57F50;
constexpr std::uintptr_t USN2Statics_GetLocalPlayer = 0x07B32C80;
constexpr std::uintptr_t UNetDriver_StaticClass = 0x0462D4C0;
constexpr std::uintptr_t IpNetDriver_StaticClass = 0x05947A50;
constexpr std::uintptr_t UWEVoiceChatWorldSubsystem_Tick = 0x06832680;
constexpr std::uintptr_t UWorld_Listen = 0x04F075E0;
constexpr std::uintptr_t UWorld_InternalGetNetMode = 0x04F06250;
constexpr std::uintptr_t USN2AssetRegistry_GetAllCraftingRecipes = 0x07B303F0;
constexpr std::uintptr_t UObjectBaseUtility_GetPathName = 0x01861570;
constexpr std::uintptr_t FMemory_Free = 0x013E6B70;
constexpr std::uintptr_t FSoftObjectPath_GetAssetName = 0x05742E80;
constexpr std::uintptr_t StaticConstructObject_Internal = 0x01875CF0;
constexpr std::uintptr_t FMemory_Malloc = 0x013F3220;
constexpr std::uintptr_t FName_ctor = 0x015B87D0;
constexpr std::uintptr_t FText_FromString = 0x0142B9A0;
constexpr std::uintptr_t FDebug_AssertFailedV = 0x01493B40;
constexpr std::uintptr_t StartCrafting = 0x069D5E80;

// --- hook prologues (first 13 bytes of the shipped functions) ---
constexpr unsigned char kPrologue_ImGui_Render[13] = {0x41, 0x55, 0x48, 0x83, 0xEC, 0x50, 0x4C, 0x8B, 0x2D, 0x43, 0x4D, 0xBF, 0x07};
constexpr unsigned char kPrologue_UGameViewportClient_Tick[13] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74};
constexpr unsigned char kPrologue_UWorld_Tick[13] = {0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x20, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41};

}  // namespace sn2::rva
