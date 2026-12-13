"""Resolve a TPI type index to a readable name, expanding one array level.

pdb_layout.py prints the type index of each member but not what it points at,
which is exactly what is needed when a member is a TArray and the question is
"array of what?". This walks the record at a given index and prints the name,
recursing into the element type of LF_ARRAY / LF_POINTER once.
"""
import struct
import sys

from pdb_layout import (Msf, iter_type_records, pdb_path,  # noqa: E402
                        LF_CLASS, LF_CLASS19, LF_STRUCTURE, LF_STRUCTURE19)

LF_ARRAY = 0x1503
LF_POINTER = 0x1002
LF_MODIFIER = 0x1001
LF_UNION = 0x1506

NAMES = {
    LF_CLASS: "LF_CLASS", LF_STRUCTURE: "LF_STRUCTURE", LF_UNION: "LF_UNION",
    LF_ARRAY: "LF_ARRAY", LF_POINTER: "LF_POINTER", LF_MODIFIER: "LF_MODIFIER",
    LF_CLASS19: "LF_CLASS19", LF_STRUCTURE19: "LF_STRUCTURE19",
}

# Indices below 0x1000 are not TPI records: they are the fixed primitive codes
# from CVINFO.h. Without this table an array of bool prints as "elem=48" and
# then "<index 48 not found>", which reads like a broken lookup rather than
# like a primitive type - the exact confusion this tool exists to remove.
PRIMITIVES = {
    0x00: "T_NOTYPE", 0x01: "T_ABS", 0x02: "T_SEGMENT", 0x03: "T_VOID",
    0x04: "T_CURRENCY", 0x05: "T_NBASICSTR", 0x06: "T_FBASICSTR",
    0x07: "T_NOTTRANS", 0x08: "T_HRESULT", 0x09: "T_PCODEOBJ",
    0x10: "char", 0x11: "short", 0x12: "long", 0x13: "long",
    0x14: "int64", 0x15: "int128", 0x16: "int128",
    0x20: "unsigned char", 0x21: "unsigned short", 0x22: "unsigned long",
    0x23: "unsigned long", 0x24: "unsigned int64", 0x25: "unsigned int128",
    0x26: "unsigned int128",
    0x30: "bool", 0x31: "bool16", 0x32: "bool32", 0x33: "bool64",
    0x40: "float", 0x41: "double", 0x42: "long double",
    0x43: "float16", 0x44: "float128", 0x45: "float48", 0x46: "float32pp",
    0x50: "complex32", 0x51: "complex64", 0x52: "complex80",
    0x53: "complex128", 0x54: "complex32pp",
    0x68: "int8", 0x69: "unsigned int8",
    0x70: "char", 0x71: "wchar_t", 0x72: "int16", 0x73: "unsigned int16",
    0x74: "int32", 0x75: "unsigned int32",
    0x76: "int64", 0x77: "unsigned int64",
    0x78: "int128", 0x79: "unsigned int128",
    0x7A: "char16_t", 0x7B: "char32_t", 0x7C: "char8_t",
}
PRIMITIVE_LIMIT = 0x1000


def read_numeric(buf, pos):
    """Same encoding rules the TPI uses for its variable-length header numbers."""
    value = struct.unpack_from("<H", buf, pos)[0]
    if value < 0x8000:
        return value, pos + 2
    if value == 0x8000:
        return struct.unpack_from("<I", buf, pos + 2)[0], pos + 6
    return 0, pos + 2


def _record_name(payload):
    """Name of an LF_CLASS/LF_STRUCTURE record, past the numeric size field."""
    _, after = read_numeric(payload, 16)
    return payload[after:].split(b"\0")[0].decode("utf-8", "replace")


def describe(tpi, index, depth=0):
    pad = "  " * depth
    if index < PRIMITIVE_LIMIT:
        print("%s%s (primitive 0x%02X)" % (pad, PRIMITIVES.get(index, "?"), index))
        return
    for idx, kind, payload, _body, pos in iter_type_records(tpi):
        if idx != index:
            continue
        label = NAMES.get(kind, "kind 0x%X" % kind)
        if kind == LF_ARRAY:
            # LF_ARRAY: elem_type(idx), index_type(idx), size(numeric), name
            elem, _ = read_numeric(payload, 0)
            _size, after = read_numeric(payload, 8)
            name = payload[after:].split(b"\0")[0].decode("utf-8", "replace")
            print("%s%s elem=%d%s" % (pad, label, elem,
                                      (" name=%r" % name) if name else ""))
            describe(tpi, elem, depth + 1)
        elif kind == LF_POINTER:
            target, _ = read_numeric(payload, 0)
            print("%s%s -> %d" % (pad, label, target))
            describe(tpi, target, depth + 1)
        elif kind in (LF_CLASS, LF_STRUCTURE, LF_UNION, LF_CLASS19, LF_STRUCTURE19):
            size, after = read_numeric(payload, 16)
            name = payload[after:].split(b"\0")[0].decode("utf-8", "replace")
            field = struct.unpack_from("<I", payload, 4)[0]
            if field == 0 and size == 0:
                # A forward declaration: the full definition is a *separate*
                # record with the same name. Member type indices can point at
                # the forward decl (ImGuiIO::MousePos -> 0x684568 does), so
                # stopping here with "size=0" would look like a bad lookup.
                print("%s%s %r size=0 (forward decl -> resolving definition)"
                      % (pad, label, name))
                for real_idx, real_kind, _p, _b, _pos in iter_type_records(tpi):
                    if real_kind not in (LF_CLASS, LF_STRUCTURE, LF_UNION,
                                         LF_CLASS19, LF_STRUCTURE19):
                        continue
                    if real_idx == index:
                        continue
                    yield_name = _record_name(_p)
                    if yield_name == name:
                        real_size, _ = read_numeric(_p, 16)
                        if real_size:
                            describe(tpi, real_idx, depth + 1)
                            return
                return
            print("%s%s %r size=%s" % (pad, label, name, size))
        elif kind == LF_MODIFIER:
            target, _ = read_numeric(payload, 0)
            print("%s%s -> %d" % (pad, label, target))
            describe(tpi, target, depth + 1)
        else:
            print("%s%s (unexpanded, %d bytes)" % (pad, label, len(payload)))
        return
    print("%s<index %d not found>" % (pad, index))


def main():
    if len(sys.argv) < 2:
        print("usage: type_at.py INDEX [INDEX...]")
        return 2
    msf = Msf(pdb_path())
    tpi = msf.read_stream(2)
    for arg in sys.argv[1:]:
        describe(tpi, int(arg, 0))
    return 0


if __name__ == "__main__":
    sys.exit(main())
