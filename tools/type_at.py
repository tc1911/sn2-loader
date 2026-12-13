"""Resolve a TPI type index to a readable name, expanding one array level.

pdb_layout.py prints the type index of each member but not what it points at,
which is exactly what is needed when a member is a TArray and the question is
"array of what?". This walks the record at a given index and prints the name,
recursing into the element type of LF_ARRAY / LF_POINTER once.

Two different encodings live inside a TPI record and must not be mixed up:
type indices are fixed 4-byte values, while numeric fields such as sizes use
the CVINFO leaf codes (LF_SHORT, LF_ULONG, ...). Treating a size as an index
turns every type larger than 32767 bytes into "size=0" with a mangled name.
"""
import struct
import sys

from pdb_layout import (Msf, iter_type_records, pdb_path, read_cstr,  # noqa: E402
                        read_numeric, LF_CLASS, LF_CLASS19, LF_STRUCTURE,
                        LF_STRUCTURE19)

LF_ARRAY = 0x1503
LF_POINTER = 0x1002
LF_MODIFIER = 0x1001
LF_UNION = 0x1506
LF_ENUM = 0x1507
LF_PROCEDURE = 0x1008

AGGREGATES = (LF_CLASS, LF_STRUCTURE, LF_UNION, LF_CLASS19, LF_STRUCTURE19)

NAMES = {
    LF_CLASS: "LF_CLASS", LF_STRUCTURE: "LF_STRUCTURE", LF_UNION: "LF_UNION",
    LF_ARRAY: "LF_ARRAY", LF_POINTER: "LF_POINTER", LF_MODIFIER: "LF_MODIFIER",
    LF_CLASS19: "LF_CLASS19", LF_STRUCTURE19: "LF_STRUCTURE19",
    LF_ENUM: "LF_ENUM", LF_PROCEDURE: "LF_PROCEDURE",
}

# Indices below 0x1000 are not TPI records: they are the fixed primitive codes
# from CVINFO.h. Without this table an array of bool prints as "elem=48" and
# then "<index 48 not found>", which reads like a broken lookup rather than
# like a primitive type - the exact confusion this tool exists to remove.
PRIMITIVES = {
    0x00: "T_NOTYPE", 0x01: "T_ABS", 0x02: "T_SEGMENT", 0x03: "T_VOID",
    0x04: "T_CURRENCY", 0x05: "T_NBASICSTR", 0x06: "T_FBASICSTR",
    0x07: "T_NOTTRANS", 0x08: "T_HRESULT", 0x09: "T_PCODEOBJ",
    0x10: "T_CHAR", 0x11: "T_SHORT", 0x12: "T_LONG", 0x13: "T_QUAD",
    0x14: "T_OCT", 0x15: "T_UOCT", 0x16: "T_ENUM",
    0x20: "T_UCHAR", 0x21: "T_USHORT", 0x23: "T_ULONG", 0x24: "T_UQUAD",
    0x25: "T_UOCT", 0x26: "T_UDOUBLE",
    0x30: "T_BOOL08", 0x31: "T_BOOL16", 0x32: "T_BOOL32", 0x33: "T_BOOL64",
    0x40: "T_REAL32", 0x41: "T_REAL64", 0x42: "T_REAL80",
    0x43: "T_REAL128", 0x44: "T_REAL48", 0x45: "T_REAL32PP",
    0x46: "T_REAL16",
    0x50: "T_CPLX32", 0x51: "T_CPLX64", 0x52: "T_CPLX80",
    0x53: "T_CPLX128", 0x54: "T_CPLX32PP",
    0x68: "T_INT8", 0x69: "T_UINT8",
    0x70: "T_RCHAR", 0x71: "T_WCHAR", 0x72: "T_INT2", 0x73: "T_UINT2",
    0x74: "T_INT4", 0x75: "T_UINT4", 0x76: "T_INT8", 0x77: "T_UINT8",
    0x78: "T_INT16", 0x79: "T_UINT16",
    0x7A: "T_CHAR16", 0x7B: "T_CHAR32", 0x7C: "T_CHAR8",
}
PRIMITIVE_LIMIT = 0x1000


def read_type_index(buf, pos):
    """Type index: always four bytes inside a TPI record."""
    return struct.unpack_from("<I", buf, pos)[0], pos + 4


def aggregate_name(kind, payload):
    """(fieldlist index, size, name) of an LF_CLASS/STRUCTURE/UNION record."""
    field = struct.unpack_from("<I", payload, 4)[0]
    offset = 8 if kind == LF_UNION else 16
    size, after = read_numeric(payload, offset)
    name, _ = read_cstr(payload, after)
    return field, size, name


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
            elem, after_elem = read_type_index(payload, 0)
            _index_type, after_index = read_type_index(payload, after_elem)
            size, after = read_numeric(payload, after_index)
            name, _ = read_cstr(payload, after)
            print("%s%s elem=%d size=%s%s" % (
                pad, label, elem, size, (" name=%r" % name) if name else ""))
            describe(tpi, elem, depth + 1)
        elif kind == LF_POINTER:
            target, _ = read_type_index(payload, 0)
            print("%s%s -> %d" % (pad, label, target))
            describe(tpi, target, depth + 1)
        elif kind in AGGREGATES:
            field, size, name = aggregate_name(kind, payload)
            if field == 0 and size == 0:
                # A forward declaration: the full definition is a *separate*
                # record with the same name. Member type indices can point at
                # the forward decl (ImGuiIO::MousePos -> 0x684568 does), so
                # stopping here with "size=0" would look like a bad lookup.
                print("%s%s %r size=0 (forward decl -> resolving definition)"
                      % (pad, label, name))
                for real_idx, real_kind, real_payload, _b, _pos in \
                        iter_type_records(tpi):
                    if real_kind not in AGGREGATES or real_idx == index:
                        continue
                    _, real_size, real_name = aggregate_name(real_kind,
                                                             real_payload)
                    if real_name == name and real_size:
                        describe(tpi, real_idx, depth + 1)
                        return
                return
            print("%s%s %r size=%s" % (pad, label, name, size))
        elif kind == LF_ENUM:
            # LF_ENUM: count, prop, underlying type(idx), fieldlist(idx), name
            underlying, after = read_type_index(payload, 4)
            _field = struct.unpack_from("<I", payload, after)[0]
            name, _ = read_cstr(payload, after + 4)
            print("%s%s %r underlying=%d" % (pad, label, name, underlying))
        elif kind == LF_MODIFIER:
            target, _ = read_type_index(payload, 0)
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
