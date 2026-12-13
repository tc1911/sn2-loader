"""Find TPI records whose name contains a substring.

pdb_layout.py looks up one exact name. When the question is "what is this
thing called", an exact lookup cannot answer it - this searches every class,
struct and union name for a substring and prints the matches with their size,
so the right name can then be fed back to pdb_layout.py.
"""
import sys

from pdb_layout import Msf, iter_type_records, pdb_path
from type_at import AGGREGATES, aggregate_name


def main():
    if len(sys.argv) < 2:
        print("usage: find_type.py SUBSTRING [SUBSTRING...]")
        return 2
    needles = [n.lower() for n in sys.argv[1:]]
    msf = Msf(pdb_path())
    tpi = msf.read_stream(2)
    for index, kind, payload, _body, _pos in iter_type_records(tpi):
        if kind not in AGGREGATES:
            continue
        field, size, name = aggregate_name(kind, payload)
        if not name:
            continue
        low = name.lower()
        if any(n in low for n in needles):
            print("%-58s size=%-6s type=0x%X fieldlist=0x%X"
                  % (name, size, index, field))
    return 0


if __name__ == "__main__":
    sys.exit(main())
