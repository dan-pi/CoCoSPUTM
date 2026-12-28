#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Turn an lwlink map into an lwasm source of absolute symbols.

Banked modules are linked separately at $2000. To call into the main program
(and reuse its C functions and globals), a module links against an object
that defines every global symbol of the main program at its final address.

Only C-level symbols are exported: CMOC prefixes every C function and
global with an underscore. Everything else in the map is either local to
one object (CMOC's L00012 labels, bss_start, funcend_...) or a CMOC runtime
helper; a module links its own copies of the helpers it uses from the CMOC
libraries, which costs a few bytes but avoids depending on what the main
program happened to pull in.

Usage: syms_from_map.py main.map out.asm
"""

import re
import sys

SYMBOL_RE = re.compile(r"^Symbol: (\S+) \(([^)]*)\) = ([0-9A-Fa-f]{4})$")
IDENT_RE = re.compile(r"^_[A-Za-z0-9_]+$")


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    map_path, out_path = sys.argv[1], sys.argv[2]

    symbols = {}
    with open(map_path, encoding="latin-1") as f:
        for line in f:
            m = SYMBOL_RE.match(line.rstrip("\n"))
            if not m:
                continue
            name, _origin, addr = m.groups()
            if not IDENT_RE.match(name):
                continue
            value = int(addr, 16)
            if name in symbols and symbols[name] != value:
                print(f"error: {name} has two addresses in {map_path}", file=sys.stderr)
                return 1
            symbols[name] = value

    with open(out_path, "w", encoding="ascii") as out:
        out.write(f"; Generated from {map_path} by tools/coco3/syms_from_map.py. Do not edit.\n")
        # lwasm only writes symbols that live in a section. The section is
        # empty, so it adds no bytes to the module.
        out.write("\tSECTION\timports\n")
        for name in sorted(symbols):
            out.write(f"{name}\tEXPORT\n")
        for name in sorted(symbols):
            out.write(f"{name}\tEQU\t${symbols[name]:04X}\n")
        out.write("\tENDSECTION\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
