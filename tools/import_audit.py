"""Audit the DLL proxy slot before shipping the loader.

The loader stands in for a DLL the game imports (`dwmapi.dll` by default), so it
must export every function every module imports from that name. This walks the
exe and every DLL next to it and prints:

  * which modules import the target DLL,
  * which functions they import,
  * which of those the loader must export.

    python tools/import_audit.py            # dwmapi.dll
    python tools/import_audit.py tbs.dll

Exit code is 1 when an imported function is not among the loader's exports.
"""

import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from gamepaths import exe_path  # noqa: E402

DEFAULT_TARGET = "dwmapi.dll"

# Functions the proxy DLL implements (loader/src/proxy.cpp).
PROXY_EXPORTS = {
    "dwmapi.dll": {
        "DwmIsCompositionEnabled",
        "DwmSetWindowAttribute",
        "DwmFlush",
        "DwmGetCompositionTimingInfo",
    },
    "tbs.dll": {"Tbsi_GetDeviceInfo"},
}


def sections_of(data):
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    coff = pe + 4
    count = struct.unpack_from("<H", data, coff + 2)[0]
    optional_size = struct.unpack_from("<H", data, coff + 16)[0]
    optional = coff + 20
    magic = struct.unpack_from("<H", data, optional)[0]
    data_dir = optional + (112 if magic == 0x20B else 96)
    import_rva, _ = struct.unpack_from("<II", data, data_dir + 8)
    table = optional + optional_size
    sections = []
    for i in range(count):
        entry = table + i * 40
        virtual_size, virtual_address, raw_size, raw_pointer = struct.unpack_from(
            "<IIII", data, entry + 8)
        sections.append((virtual_address, virtual_size, raw_pointer, raw_size))
    return sections, import_rva


def rva_to_offset(sections, rva):
    for virtual_address, virtual_size, raw_pointer, raw_size in sections:
        if virtual_address <= rva < virtual_address + max(virtual_size, raw_size):
            return raw_pointer + (rva - virtual_address)
    raise ValueError("rva 0x%X outside the image" % rva)


def imports_of(path):
    with open(path, "rb") as f:
        data = f.read()
    try:
        sections, import_rva = sections_of(data)
    except (struct.error, ValueError):
        return {}
    if import_rva == 0:
        return {}

    result = {}
    offset = rva_to_offset(sections, import_rva)
    index = 0
    while True:
        entry = offset + index * 20
        name_rva = struct.unpack_from("<I", data, entry + 12)[0]
        if name_rva == 0:
            break
        name_offset = rva_to_offset(sections, name_rva)
        end = data.find(b"\0", name_offset)
        dll = data[name_offset:end].decode("ascii", "replace")
        thunk_rva = struct.unpack_from("<I", data, entry)[0]
        functions = []
        if thunk_rva:
            thunk_offset = rva_to_offset(sections, thunk_rva)
            j = 0
            while True:
                thunk = struct.unpack_from("<Q", data, thunk_offset + j * 8)[0]
                if thunk == 0:
                    break
                if not thunk & (1 << 63):
                    import_offset = rva_to_offset(sections, thunk & 0x7FFFFFFF)
                    name_end = data.find(b"\0", import_offset + 2)
                    functions.append(
                        data[import_offset + 2:name_end].decode("ascii", "replace"))
                j += 1
        result[dll.lower()] = functions
        index += 1
    return result


def module_files(exe):
    directory = os.path.dirname(exe)
    yield exe
    for name in sorted(os.listdir(directory)):
        if name.lower().endswith(".dll"):
            yield os.path.join(directory, name)
    engine = os.path.join(directory, "..", "..", "..", "Engine", "Binaries", "Win64")
    if os.path.isdir(engine):
        for name in sorted(os.listdir(engine)):
            if name.lower().endswith(".dll"):
                yield os.path.join(engine, name)


def main():
    target = sys.argv[1].lower() if len(sys.argv) > 1 else DEFAULT_TARGET
    try:
        exe = exe_path()
    except RuntimeError as exc:
        print(exc, file=sys.stderr)
        return 1

    imported = set()
    users = []
    for path in module_files(exe):
        try:
            table = imports_of(path)
        except (OSError, ValueError, struct.error):
            continue
        if target in table:
            users.append((os.path.basename(path), table[target]))
            imported.update(table[target])

    if not users:
        print("no module imports %s" % target)
        return 0

    print("%s is imported by %d module(s):" % (target, len(users)))
    for name, functions in users:
        print("  %-40s %s" % (name, ", ".join(functions) if functions else "(by ordinal)"))

    expected = PROXY_EXPORTS.get(target)
    if expected is None:
        print("\nno known proxy export list for %s; imports above must all exist"
              % target)
        return 0

    missing = sorted(imported - expected)
    unused = sorted(expected - imported)
    print("\nloader exports required : %s" % ", ".join(sorted(imported)))
    if unused:
        print("extra exports (harmless) : %s" % ", ".join(unused))
    if missing:
        print("\nMISSING EXPORTS: %s" % ", ".join(missing), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
