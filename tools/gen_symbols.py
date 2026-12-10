"""Regenerate loader/src/engine_offsets.h from the game's shipped PDB.

Every RVA the loader hands to plugins is resolved here, by exact MSVC decorated
name, and emitted as a C++ header. Re-run after a game update:

    python tools/gen_symbols.py

Exit code is non-zero if the PDB is missing or any required symbol cannot be
found, so a build script can refuse to produce a partially resolved table.
"""

import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

sys.path.insert(0, HERE)
from gamepaths import exe_path, pdb_path  # noqa: E402

OUT = os.path.join(ROOT, "loader", "src", "engine_offsets.h")

S_PUB32 = 0x110E


class Msf:
    def __init__(self, path):
        self.f = open(path, "rb")
        header = self.f.read(64)
        if not header[:32].startswith(b"Microsoft C/C++ MSF 7.00"):
            raise RuntimeError("not an MSF 7.0 PDB")
        (self.block_size, _, _, self.dir_bytes, _,
         self.block_map_addr) = struct.unpack_from("<IIIIII", header, 32)
        blocks = (self.dir_bytes + self.block_size - 1) // self.block_size
        self.f.seek(self.block_map_addr * self.block_size)
        directory = struct.unpack("<%dI" % blocks, self.f.read(blocks * 4))
        raw = b"".join(self._block(b) for b in directory)[:self.dir_bytes]
        count = struct.unpack_from("<I", raw, 0)[0]
        sizes = struct.unpack_from("<%dI" % count, raw, 4)
        offset = 4 + count * 4
        self.streams = []
        for size in sizes:
            if size == 0xFFFFFFFF:
                self.streams.append((0, []))
                continue
            k = (size + self.block_size - 1) // self.block_size
            ids = struct.unpack_from("<%dI" % k, raw, offset) if k else ()
            offset += k * 4
            self.streams.append((size, list(ids)))

    def _block(self, index):
        self.f.seek(index * self.block_size)
        return self.f.read(self.block_size)

    def read_stream(self, index):
        size, blocks = self.streams[index]
        return b"".join(self._block(b) for b in blocks)[:size]


def read_pe_sections(path):
    """Return [(name, virtual_address, virtual_size, raw_pointer, raw_size)]."""
    with open(path, "rb") as f:
        data = f.read()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    coff = pe + 4
    sections = struct.unpack_from("<H", data, coff + 2)[0]
    optional_size = struct.unpack_from("<H", data, coff + 16)[0]
    optional = coff + 20
    table = optional + optional_size
    out = []
    for i in range(sections):
        entry = table + i * 40
        name = data[entry:entry + 8].rstrip(b"\0").decode("ascii", "replace")
        virtual_size, virtual_address, raw_size, raw_pointer = struct.unpack_from(
            "<IIII", data, entry + 8)
        out.append((name, virtual_address, virtual_size, raw_pointer, raw_size))
    return out


def read_rva(data, sections, rva, count):
    """Read `count` bytes of the on-disk image at `rva`."""
    for _, virtual_address, virtual_size, raw_pointer, raw_size in sections:
        if virtual_address <= rva < virtual_address + max(virtual_size, raw_size):
            offset = raw_pointer + (rva - virtual_address)
            return data[offset:offset + count]
    return None


def read_build_label(exe):
    """Build label from <install>/version.json (UTF-16LE, with BOM)."""
    directory = os.path.dirname(os.path.abspath(exe))
    path = ""
    for _ in range(5):
        candidate = os.path.join(directory, "version.json")
        if os.path.isfile(candidate):
            path = candidate
            break
        parent = os.path.dirname(directory)
        if parent == directory:
            break
        directory = parent
    if not path:
        return "unknown", 0
    try:
        with open(path, "rb") as f:
            raw = f.read()
        if raw[:2] in (b"\xff\xfe", b"\xfe\xff"):
            text = raw.decode("utf-16", "replace")
        else:
            text = raw.decode("utf-8-sig", "replace")
        info = json.loads(text)
        return str(info.get("build_server_label", "unknown")), int(
            info.get("changelist", 0))
    except (OSError, ValueError):
        return "unknown", 0


HOOK_PROLOGUES = [
    ("ImGui_Render", "kPrologue_ImGui_Render"),
    ("UGameViewportClient_Tick", "kPrologue_UGameViewportClient_Tick"),
    ("UWorld_Tick", "kPrologue_UWorld_Tick"),
]


def iter_public_symbols(msf, sections):
    """Yield (decorated name, rva) for every S_PUB32 record."""
    dbi = msf.read_stream(3)
    symrec = struct.unpack_from("<H", dbi, 20)[0]
    body = msf.read_stream(symrec)
    pos, total = 0, len(body)
    while pos + 4 <= total:
        length = struct.unpack_from("<H", body, pos)[0]
        if length < 2 or pos + 2 + length > total:
            break
        if struct.unpack_from("<H", body, pos + 2)[0] == S_PUB32 and length > 10:
            offset, section = struct.unpack_from("<IH", body, pos + 8)
            end = body.find(b"\0", pos + 14)
            if end > 0 and 1 <= section <= len(sections):
                name = body[pos + 14:end].decode("utf-8", "replace")
                yield name, sections[section - 1][1] + offset
        pos += 2 + length


# (C++ constant, exact MSVC decorated name, group)
WANTED = [
    ("ImGui_NewFrame", "?NewFrame@ImGui@@YAXXZ", "imgui"),
    ("ImGui_Render", "?Render@ImGui@@YAXXZ", "imgui"),
    ("ImGui_GetForegroundDrawList",
     "?GetForegroundDrawList@ImGui@@YAPEAUImDrawList@@XZ", "imgui"),
    ("ImGui_GetIO", "?GetIO@ImGui@@YAAEAUImGuiIO@@XZ", "imgui"),
    ("ImDrawList_AddLine", "?AddLine@ImDrawList@@QEAAXAEBUImVec2@@0IM@Z", "imgui"),
    ("ImDrawList_AddCircle", "?AddCircle@ImDrawList@@QEAAXAEBUImVec2@@MIHM@Z", "imgui"),
    ("ImDrawList_AddCircleFilled", "?AddCircleFilled@ImDrawList@@QEAAXAEBUImVec2@@MIH@Z",
     "imgui"),
    ("ImDrawList_AddRect", "?AddRect@ImDrawList@@QEAAXAEBUImVec2@@0IMHM@Z", "imgui"),
    ("ImDrawList_AddRectFilled", "?AddRectFilled@ImDrawList@@QEAAXAEBUImVec2@@0IMH@Z",
     "imgui"),
    ("ImDrawList_AddTriangleFilled", "?AddTriangleFilled@ImDrawList@@QEAAXAEBUImVec2@@00I@Z",
     "imgui"),
    ("ImDrawList_AddPolyline", "?AddPolyline@ImDrawList@@QEAAXPEBUImVec2@@HIHM@Z", "imgui"),
    ("ImDrawList_AddConvexPolyFilled",
     "?AddConvexPolyFilled@ImDrawList@@QEAAXPEBUImVec2@@HI@Z", "imgui"),
    ("ImDrawList_AddText", "?AddText@ImDrawList@@QEAAXAEBUImVec2@@IPEBD1@Z", "imgui"),
    ("ImDrawList_PathArcTo", "?PathArcTo@ImDrawList@@QEAAXAEBUImVec2@@MMMH@Z", "imgui"),

    ("UGameViewportClient_Tick", "?Tick@UGameViewportClient@@UEAAXM@Z", "game"),
    ("UWorld_Tick", "?Tick@UWorld@@QEAAXW4ELevelTick@@M@Z", "game"),
    ("GEngine", "?GEngine@@3PEAVUEngine@@EA", "game"),
    ("GWorld", "?GWorld@@3VUWorldProxy@@A", "game"),
    ("GIsRequestingExit", "?GIsRequestingExit@@3_NA", "game"),
    ("GUObjectArray", "?GUObjectArray@@3VFUObjectArray@@A", "game"),
    ("GameplayStatics_GetPlayerPawn",
     "?GetPlayerPawn@UGameplayStatics@@SAPEAVAPawn@@PEBVUObject@@H@Z", "game"),
    ("GameplayStatics_GetPlayerCharacter",
     "?GetPlayerCharacter@UGameplayStatics@@SAPEAVACharacter@@PEBVUObject@@H@Z", "game"),
    ("GameplayStatics_GetAllActorsOfClass",
     "?GetAllActorsOfClass@UGameplayStatics@@SAXPEBVUObject@@V?$TSubclassOf@VAActor@@@@AEAV?$TArray@PEAVAActor@@V?$TSizedDefaultAllocator@$0CA@@@@@@Z",
     "game"),
    ("GameplayStatics_ProjectWorldToScreen",
     "?ProjectWorldToScreen@UGameplayStatics@@SA_NPEBVAPlayerController@@AEBU?$TVector@N@Math@UE@@AEAU?$TVector2@N@45@_N@Z",
     "game"),
    ("Actor_GetActorLocation", "?GetActorLocation@AActor@@QEBA?AU?$TVector@N@Math@UE@@XZ",
     "game"),
    ("Actor_GetActorForwardVector",
     "?GetActorForwardVector@AActor@@QEBA?AU?$TVector@N@Math@UE@@XZ", "game"),
    ("Pawn_GetPawnViewLocation",
     "?GetPawnViewLocation@APawn@@UEBA?AU?$TVector@N@Math@UE@@XZ", "game"),
    ("PlayerController_GetLocalPlayer",
     "?GetLocalPlayer@APlayerController@@QEBAPEAVULocalPlayer@@XZ", "game"),
    ("GetFirstLocalPlayerController",
     "?GetFirstLocalPlayerController@UEngine@@QEAAPEAVAPlayerController@@PEBVUWorld@@@Z",
     "game"),
    ("StaticLoadClass",
     "?StaticLoadClass@@YAPEAVUClass@@PEAV1@PEAVUObject@@V?$TStringView@_W@@2IPEAVUPackageMap@@@Z",
     "game"),
    ("UEngine_SetClientTravel",
     "?SetClientTravel@UEngine@@QEAAXPEAVUWorld@@PEB_WW4ETravelType@@@Z", "game"),
    ("USN2LocalPlayer_GetGameLoginOptions",
     "?GetGameLoginOptions@USN2LocalPlayer@@UEBA?AVFString@@XZ", "game"),
    ("USN2Statics_GetLocalPlayer",
     "?GetLocalPlayer@USN2Statics@@SAPEAVUSN2LocalPlayer@@PEAVUObject@@@Z", "game"),
    ("UNetDriver_StaticClass", "?StaticClass@UNetDriver@@SAPEAVUClass@@XZ", "game"),
    ("IpNetDriver_StaticClass", "?StaticClass@UIpNetDriver@@SAPEAVUClass@@XZ", "game"),
    ("UWEVoiceChatWorldSubsystem_Tick",
     "?Tick@UUWEVoiceChatWorldSubsystem@@UEAAXM@Z", "game"),
    ("UWorld_Listen", "?Listen@UWorld@@QEAA_NAEAUFURL@@@Z", "game"),
    ("UWorld_InternalGetNetMode", "?InternalGetNetMode@UWorld@@AEBA?AW4ENetMode@@XZ", "game"),
    ("USN2AssetRegistry_GetAllCraftingRecipes",
     "?GetAllCraftingRecipes@USN2AssetRegistry@@SA?AV?$TArray@PEAVUUWECraftingRecipe@@V?$TSizedDefaultAllocator@$0CA@@@@@XZ",
     "game"),
    ("UObjectBaseUtility_GetPathName",
     "?GetPathName@UObjectBaseUtility@@QEBA?AVFString@@PEBVUObject@@@Z", "game"),
    ("FMemory_Free", "?Free@FMemory@@SAXPEAX@Z", "game"),
    ("FSoftObjectPath_GetAssetName",
     "?GetAssetName@FSoftObjectPath@@QEBA?AVFString@@XZ", "game"),
    ("StaticConstructObject_Internal",
     "?StaticConstructObject_Internal@@YAPEAVUObject@@AEBUFStaticConstructObjectParameters@@@Z",
     "game"),
    ("FMemory_Malloc", "?Malloc@FMemory@@SAPEAX_KI@Z", "game"),
    ("FName_ctor", "??0FName@@QEAA@PEB_W@Z", "game"),
    ("FText_FromString", "?FromString@FText@@SA?AV1@PEB_W@Z", "game"),
    ("FDebug_AssertFailedV", "?AssertFailedV@FDebug@@SAXPEBD0HPEB_WPEAD@Z", "game"),
    ("StartCrafting",
     "?StartCrafting@UUWECrafterComponent@@QEAAXPEAVUUWECraftingRecipe@@V?$TScriptInterface@VIUWEItemPickup@@@@PEAVUUWECraftingComponent@@_N@Z",
     "game"),
]

GROUPS = {
    "imgui": "ImGui / ImDrawList",
    "game": "engine / game",
}


def verify_table():
    """Check that the committed header defines every symbol we require.

    This runs without the game or PDB and catches drift between WANTED and
    engine_offsets.h (e.g. after a hand edit or a half-finished regeneration).
    """
    if not os.path.exists(OUT):
        print("header not found: %s" % OUT, file=sys.stderr)
        return 1
    with open(OUT, "r", encoding="utf-8") as f:
        text = f.read()
    missing = []
    for constant, _, _ in WANTED:
        if ("constexpr std::uintptr_t %s = 0x" % constant) not in text:
            missing.append(constant)
    if 'constexpr const char* kBuild = "' not in text:
        missing.append("kBuild")
    if missing:
        print("engine_offsets.h is missing:", file=sys.stderr)
        for constant in missing:
            print("  %s" % constant, file=sys.stderr)
        return 2

    # When the game is installed, check the header against the actual binary:
    # the prologues encode the build, so a stale table is caught here.
    try:
        exe = exe_path()
    except RuntimeError:
        exe = ""
    if exe and os.path.isfile(exe):
        sections = read_pe_sections(exe)
        with open(exe, "rb") as f:
            image = f.read()
        build_label, _ = read_build_label(exe)
        if 'constexpr const char* kBuild = "%s";' % build_label not in text:
            print("engine_offsets.h build label does not match %s" % build_label,
                  file=sys.stderr)
            return 3
        rvas = dict((c, int(v, 16)) for c, v in
                    re.findall(
                        r"constexpr std::uintptr_t (\w+) = 0x([0-9A-Fa-f]+);", text))
        for constant, array_name in HOOK_PROLOGUES:
            expected = read_rva(image, sections, rvas[constant], 13)
            line = re.search(
                r"constexpr unsigned char %s\[13\] = \{([^}]*)\};" % array_name,
                text)
            if line is None or expected is None:
                print("prologue entry missing for %s" % constant, file=sys.stderr)
                return 3
            values = [int(v.strip(), 16) for v in line.group(1).split(",")]
            if values != list(expected):
                print("prologue mismatch for %s (header is stale; "
                      "re-run gen_symbols.py)" % constant, file=sys.stderr)
                return 3

    print("engine_offsets.h matches gen_symbols.py (%d symbols)" % len(WANTED))
    return 0


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "--verify":
        return verify_table()

    try:
        pdb = pdb_path()
        exe = exe_path()
    except RuntimeError as exc:
        print(exc, file=sys.stderr)
        return 1
    if not os.path.exists(pdb):
        print("PDB not found: %s" % pdb, file=sys.stderr)
        print("Set SN2_GAME_DIR (install root) or SN2_DIR (Binaries/Win64).", file=sys.stderr)
        return 1

    sections = read_pe_sections(exe)
    with open(exe, "rb") as f:
        image = f.read()
    build_label, changelist = read_build_label(exe)
    msf = Msf(pdb)
    print("scanning %s ..." % pdb)

    found = {}
    wanted = {decorated: constant for constant, decorated, _ in WANTED}
    total = 0
    for name, rva in iter_public_symbols(msf, sections):
        total += 1
        constant = wanted.get(name)
        if constant is not None and constant not in found:
            found[constant] = rva

    print("scanned %d public symbols, matched %d / %d"
          % (total, len(found), len(WANTED)))

    missing = [c for c, _, _ in WANTED if c not in found]
    if missing:
        print("\nMISSING SYMBOLS:", file=sys.stderr)
        for constant in missing:
            print("  %s" % constant, file=sys.stderr)
        print("\nThe game build changed; refusing to write a partial table.",
              file=sys.stderr)
        return 2

    prologues = {}
    for constant, array_name in HOOK_PROLOGUES:
        rva = found[constant]
        data = read_rva(image, sections, rva, 13)
        if data is None or len(data) != 13:
            print("cannot read prologue bytes for %s" % constant, file=sys.stderr)
            return 3
        if data[0] in (0xE9, 0xEB):
            print("%s is already patched in the shipped exe" % constant,
                  file=sys.stderr)
            return 3
        prologues[array_name] = data

    lines = [
        "// engine_offsets.h - GENERATED FILE, DO NOT EDIT.",
        "//",
        "// Produced by tools/gen_symbols.py from the PDB shipped with the game",
        "// (Steam \"experimental\" branch). Re-run after a game update:",
        "//",
        "//     python tools/gen_symbols.py",
        "//",
        "// Every value is image-base relative (RVA). Add the module base from",
        "// GetModuleHandleW(nullptr) to get an absolute address.",
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
        "namespace sn2::rva {",
        "",
        "constexpr const char* kBuild = \"%s\";" % build_label,
        "constexpr long kChangelist = %d;" % changelist,
        "",
    ]
    group = None
    for constant, _, group_name in WANTED:
        if group_name != group:
            if group is not None:
                lines.append("")
            lines.append("// --- %s -------------------------------------------" % GROUPS[group_name])
            group = group_name
        lines.append("constexpr std::uintptr_t %s = 0x%08X;" % (constant, found[constant]))
    lines.append("")
    lines.append("// --- hook prologues (first 13 bytes of the shipped functions) ---")
    for _, array_name in HOOK_PROLOGUES:
        data = prologues[array_name]
        values = ", ".join("0x%02X" % b for b in data)
        lines.append("constexpr unsigned char %s[13] = {%s};" % (array_name, values))
    lines.append("")
    lines.append("}  // namespace sn2::rva")
    lines.append("")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    print("wrote %s" % OUT)
    return 0


if __name__ == "__main__":
    sys.exit(main())
