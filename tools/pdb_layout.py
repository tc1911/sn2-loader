"""Read struct layouts from the game's shipped PDB (TPI stream).

Complements tools/gen_symbols.py, which only extracts function/data RVAs. This
module walks the CodeView type stream and returns member names with byte
offsets, which is what a script layer needs to read and patch game objects.

    python tools/pdb_layout.py UUWECraftingRecipe
    python tools/pdb_layout.py UUWECraftingRecipe --json

Encoding notes (CodeView 7):
  * A type record is {u16 length, u16 leaf, payload}.
  * LF_FIELDLIST subrecords carry no length: {u16 leaf, payload...}.
  * A "Numeric" field is either a bare u16 (< 0x8000) or {u16 leaf, value}.
  * Padding between subrecords is LF_PADn bytes (0xF0..0xFF), skipped one by one.
"""

import json
import struct
import sys

from gen_symbols import Msf, read_build_label  # noqa: F401  (reuse reader)
from gamepaths import pdb_path

LF_FIELDLIST = 0x1203
LF_MEMBER = 0x150D
LF_STMEMBER = 0x150E
LF_METHOD = 0x150F
LF_ONEMETHOD = 0x1510
LF_BCLASS = 0x1400
LF_VBCLASS = 0x1401
LF_IVBCLASS = 0x1402
LF_ENUMERATE = 0x1502

LF_CLASS = 0x1504
LF_STRUCTURE = 0x1505
LF_CLASS19 = 0x1609
LF_STRUCTURE19 = 0x1608

NUMERIC_SIZES = {
    0x8000: 1,   # LF_CHAR
    0x8001: 2,   # LF_SHORT
    0x8002: 2,   # LF_USHORT
    0x8003: 4,   # LF_LONG
    0x8004: 4,   # LF_ULONG
    0x8005: 4,   # LF_REAL32
    0x8006: 8,   # LF_REAL64
    0x8009: 8,   # LF_QUADWORD
    0x800A: 8,   # LF_UQUADWORD
}
SIGNED_CODES = {0x8000, 0x8001, 0x8003, 0x8006, 0x8009}


def read_numeric(buf, pos):
    code = struct.unpack_from("<H", buf, pos)[0]
    if code < 0x8000:
        return code, pos + 2
    pos += 2
    size = NUMERIC_SIZES.get(code)
    if size is None:
        return None, pos
    value = int.from_bytes(buf[pos:pos + size], "little",
                           signed=code in SIGNED_CODES)
    return value, pos + size


def read_cstr(buf, pos):
    end = buf.find(b"\0", pos)
    if end < 0:
        return "", pos
    return buf[pos:end].decode("utf-8", "replace"), end + 1


def iter_type_records(tpi):
    version, header_size, tmin, tmax, record_bytes = struct.unpack_from(
        "<IIIII", tpi, 0)
    body = tpi[header_size:header_size + record_bytes]
    pos = 0
    index = tmin
    while pos + 4 <= len(body):
        length = struct.unpack_from("<H", body, pos)[0]
        if length < 2 or pos + 2 + length > len(body):
            break
        kind = struct.unpack_from("<H", body, pos + 2)[0]
        payload = body[pos + 4:pos + 2 + length]
        yield index, kind, payload, body, pos
        pos += 2 + length
        index += 1


def class_records(tpi):
    """Yield (index, name, size, fieldlist_index, base_index)."""
    for index, kind, payload, _, _ in iter_type_records(tpi):
        if kind not in (LF_CLASS, LF_STRUCTURE, LF_CLASS19, LF_STRUCTURE19):
            continue
        try:
            count, prop = struct.unpack_from("<HH", payload, 0)
            field, derived = struct.unpack_from("<II", payload, 4)
            size, _ = read_numeric(payload, 16)
            name, _ = read_cstr(payload, 18 if isinstance(size, int) else 16)
            # The name offset depends on the numeric encoding of `size`.
            _, after = read_numeric(payload, 16)
            name, _ = read_cstr(payload, after)
        except struct.error:
            continue
        if name:
            yield index, name.strip(), size, field, derived


def fieldlist_offset(tpi, want_index):
    for index, kind, payload, body, pos in iter_type_records(tpi):
        if index == want_index:
            return body, pos, kind
        if index > want_index:
            return None, None, None
    return None, None, None


def parse_fieldlist(body, pos):
    """Return {'members': [(offset, name, type_index)], 'bases': [...]}."""
    length = struct.unpack_from("<H", body, pos)[0]
    end = pos + 2 + length
    p = pos + 4
    members = []
    bases = []
    while p + 2 <= end:
        # Padding between subrecords is a run of 0xF0..0xFF bytes. The leaf
        # itself always starts with a byte below 0xF0 (0x02..0x15).
        if body[p] >= 0xF0:
            p += 1
            continue
        leaf = struct.unpack_from("<H", body, p)[0]
        if leaf == LF_MEMBER:
            attr = struct.unpack_from("<H", body, p + 2)[0]
            type_index = struct.unpack_from("<I", body, p + 4)[0]
            offset, q = read_numeric(body, p + 8)
            name, q = read_cstr(body, q)
            members.append((offset, name, type_index, attr))
            p = q
        elif leaf == LF_BCLASS:
            type_index = struct.unpack_from("<I", body, p + 4)[0]
            offset, q = read_numeric(body, p + 8)
            bases.append((offset, type_index))
            p = q
        elif leaf == LF_STMEMBER:
            type_index = struct.unpack_from("<I", body, p + 4)[0]
            name, q = read_cstr(body, p + 8)
            members.append((None, name, type_index, 0))
            p = q
        elif leaf == LF_METHOD:
            q = p + 2 + 2 + 4
            _, p = read_cstr(body, q)
        elif leaf == LF_ONEMETHOD:
            q = p + 2 + 2 + 4
            _, p = read_cstr(body, q)
        elif leaf == LF_ENUMERATE:
            _, q = read_numeric(body, p + 4)
            _, p = read_cstr(body, q)
        elif leaf in (LF_VBCLASS, LF_IVBCLASS):
            q = p + 2 + 2 + 4 + 4
            _, q = read_numeric(body, q)
            _, q = read_numeric(body, q)
            p = q
        else:
            # Unknown subrecord: resynchronise on the next known leaf.
            q = p + 2
            while q + 2 <= end:
                probe = struct.unpack_from("<H", body, q)[0]
                if probe in (LF_MEMBER, LF_BCLASS, LF_STMEMBER, LF_METHOD,
                             LF_ONEMETHOD, LF_ENUMERATE):
                    break
                q += 1
            p = q
    return {"members": members, "bases": bases}


def layout_of(tpi, name):
    candidates = [(idx, rec) for idx, rec in
                  ((idx, (n, size, field, base)) for idx, n, size, field, base in
                   class_records(tpi))
                  if rec[0] == name]
    if not candidates:
        return None
    index, (_, size, field, base) = max(candidates, key=lambda kv: kv[1][1])
    body, pos, kind = fieldlist_offset(tpi, field)
    if body is None or kind != LF_FIELDLIST:
        return {"name": name, "size": size, "index": index, "members": [],
                "bases": [], "error": "fieldlist not found"}
    fields = parse_fieldlist(body, pos)
    result = {"name": name, "size": size, "index": index,
              "members": [], "bases": fields["bases"]}
    for offset, member_name, type_index, attr in fields["members"]:
        result["members"].append({
            "offset": offset, "name": member_name,
            "type": type_index, "attr": attr})
    return result


def emit_cpp(path, type_names):
    msf = Msf(pdb_path())
    tpi = msf.read_stream(2)
    lines = [
        "// recipe_layout.h - GENERATED FILE, DO NOT EDIT.",
        "//",
        "// Produced by Subnautica2_Loader/tools/pdb_layout.py --emit from the",
        "// game's shipped PDB. Re-run after a game update:",
        "//",
        "//     python tools/pdb_layout.py --emit src/recipe_layout.h \\",
        "//         UUWECraftingRecipe FCraftingRecipeOutput FCraftingRecipeRequirement",
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
        "namespace sn2kube::layout {",
        "",
    ]
    for name in type_names:
        result = layout_of(tpi, name)
        if result is None:
            print("type not found: %s" % name, file=sys.stderr)
            return 1
        struct = "".join(ch if ch.isalnum() else "_" for ch in name)
        lines.append("// %s size=%d" % (name, result["size"]))
        lines.append("namespace %s {" % struct)
        lines.append("constexpr std::uint32_t Size = %d;" % result["size"])
        for member in result["members"]:
            if not isinstance(member["offset"], int):
                continue
            lines.append("constexpr std::uint32_t %s = 0x%X;" % (
                "".join(ch if ch.isalnum() else "_" for ch in member["name"]),
                member["offset"]))
        lines.append("}  // namespace %s" % struct)
        lines.append("")
    lines.append("}  // namespace sn2kube::layout")
    lines.append("")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    print("wrote %s" % path)
    return 0


def main():
    if len(sys.argv) < 2:
        print("usage: pdb_layout.py <ClassOrStructName> [--json]", file=sys.stderr)
        print("       pdb_layout.py --emit <header> <Type> [Type...]", file=sys.stderr)
        return 2
    if sys.argv[1] == "--emit":
        if len(sys.argv) < 4:
            print("--emit needs an output path and at least one type", file=sys.stderr)
            return 2
        return emit_cpp(sys.argv[2], sys.argv[3:])
    want = sys.argv[1]
    msf = Msf(pdb_path())
    tpi = msf.read_stream(2)
    result = layout_of(tpi, want)
    if result is None:
        print("type not found: %s" % want, file=sys.stderr)
        return 1
    if "--json" in sys.argv[2:]:
        print(json.dumps(result, indent=2))
        return 0
    print("%s size=%d members=%d base=0x%X" % (
        result["name"], result["size"], len(result["members"]),
        result["bases"][0][1] if result["bases"] else 0))
    for member in result["members"]:
        offset = member["offset"]
        shown = "+0x%X" % offset if isinstance(offset, int) else "static"
        print("  %-8s %-48s type 0x%X" % (shown, member["name"], member["type"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
