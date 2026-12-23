#!/usr/bin/env python3
"""Static check of a linked engine build for missing bank switches.

Banked code shares one 16K window ($2000-$5FFF), so an instruction that names
something in the window is only right if its own bank is mapped there. This
reads the assembler listings (only what was really assembled) and the link
map, and reports every direct reference into a bank that isn't the caller's:

    call   JSR/LBSR/JMP... into another bank, or from fixed code into a bank
    data   an address in another bank taken or accessed

    check_banks.py BUILD/m5/eng-GAME

Not seen: calls through pointers, addresses worked out at run time, pointers
into a bank passed to code in another, and code that maps a bank by hand
(reported, to be looked at).

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import glob
import json
import os
import re
import sys

CALLS = {"JSR", "LBSR", "BSR", "JMP", "LBRA", "BRA"}
SYMBOL = re.compile(r"Symbol: (\S+) \((\S+)\.o\) = ([0-9A-F]{4})")
# address, bytes, (file):line, text - lines without bytes weren't assembled
LINE = re.compile(r"^[0-9A-F]{4} ([0-9A-F]*)\s*\([^)]*\):(\d+)\s+(.*)$")
SOURCE = re.compile(r"^\s*(?:[0-9A-F]{4}\s+[0-9A-F]*)?\s*\([^)]*\):(\d+)\s(.*)$")


def findings(build):
    link = os.path.join(build, "l")
    banks = json.load(open(os.path.join(link, "banks.json")))["units"]
    where = {}                                  # name -> {unit: address}
    for m in SYMBOL.finditer(open(os.path.join(build, "engine.map")).read()):
        where.setdefault(m.group(1), {})[m.group(2)] = int(m.group(3), 16)
    exported = {}                               # name -> [units that export it]
    listings = sorted(glob.glob(os.path.join(link, "*.lst")))
    for path in listings:
        unit = os.path.basename(path)[:-4]
        for line in open(path, errors="replace"):
            m = re.search(r"\):\d+\s+([A-Za-z_]\w*)\s+EXPORT\b", line)
            if m:
                exported.setdefault(m.group(1), []).append(unit)
    found = []
    for path in listings:
        unit = os.path.basename(path)[:-4]
        if unit == "thunks.asm":                # the bank switch itself
            continue
        bank = function = None
        for line in open(path, errors="replace"):
            src = SOURCE.match(line.rstrip("\n"))
            if src:
                m = re.match(r"\s*SECTION\s+(\S+)", src.group(2), re.I)
                if m:
                    b = re.match(r"code_b(\d+)$", m.group(1))
                    bank = int(b.group(1)) if b else None
                m = re.search(r"\* FUNCTION (\w+)\(\)", src.group(2))
                if m:
                    function = m.group(1)
            m = LINE.match(line.rstrip("\n"))
            if not m or not m.group(1):
                continue
            words = m.group(3).split("\t")[0].split(";")[0].split()
            if words and words[0] not in exported and words[0].upper() not in CALLS and len(words) > 2:
                words = words[1:] if words[1].isalpha() else words    # a label first
            if len(words) < 2:
                continue
            op, operand = words[0].upper(), words[1]
            if op in ("IMPORT", "EXPORT", "EQU", "FCC", "FCN"):
                continue
            for name in re.findall(r"[A-Za-z_][\w.]*", operand):
                homes = where.get(name, {})
                if unit in homes or name not in exported:
                    continue
                for owner in exported[name]:
                    address = homes.get(owner)
                    target = banks.get(owner)
                    if address is None or target is None or not 0x2000 <= address < 0x6000:
                        continue
                    if target != bank:
                        kind = "call" if op in CALLS else "data"
                        found.append((kind, unit, m.group(2), function, bank, op, name, owner, target))
    return found


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    found = findings(sys.argv[1])
    for kind, unit, line, function, bank, op, name, owner, target in found:
        here = "fixed" if bank is None else f"bank {bank}"
        print(f"{kind}: {unit}:{int(line)} ({function or '-'}, {here}): {op} {name} -> {owner}, bank {target}")
    print(f"{len(found)} reference(s) into a bank that isn't the caller's")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
