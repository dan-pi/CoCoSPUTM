#!/usr/bin/env python3
"""A linked engine build as its assembler listings and link map show it: every
assembled line with its final address, bank and unit. Used by
check_calls.py and bankguard.py. Only what was really assembled is here.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import collections
import glob
import json
import os
import re

SYMBOL = re.compile(r"Symbol: (\S+) \((\S+)\.o\) = ([0-9A-F]+)")
SECTION = re.compile(r"Section: (\S+) \((\S+)\.o\) load at ([0-9A-F]+), length ([0-9A-F]+)")
# address, bytes, (file):line, text (the source starts 9 columns on)
LINE = re.compile(r"^\s*(?:([0-9A-F]{4}) ([0-9A-F]*))?\s*\([^)]*\):(\d+)(?: {9})?(.*)$")

Line = collections.namedtuple("Line", "unit number bank function section address size label op operand")


class Build:
    def __init__(self, path):
        link = os.path.join(path, "l")
        self.banks = json.load(open(os.path.join(link, "banks.json")))["units"]
        text = open(os.path.join(path, "engine.map")).read()
        self.symbols = collections.defaultdict(dict)        # name -> {unit: address}
        for m in SYMBOL.finditer(text):
            self.symbols[m.group(1)][m.group(2)] = int(m.group(3), 16)
        loads = {(m.group(2), m.group(1)): int(m.group(3), 16) for m in SECTION.finditer(text)}
        self.lines = []
        self.exported = collections.defaultdict(list)       # name -> [units]
        for listing in sorted(glob.glob(os.path.join(link, "*.lst"))):
            self._read(listing, os.path.basename(listing)[:-4], loads)

    def _read(self, listing, unit, loads):
        section = function = bank = None
        for raw in open(listing, errors="replace"):
            m = LINE.match(raw.rstrip("\n"))
            if not m:
                continue
            offset, data, number, text = m.groups()
            found = re.search(r"\* FUNCTION (\w+)\(\)", text)
            if found:
                function = "_" + found.group(1)
            if text.startswith(("*", ";")):
                continue
            code = re.split(r"\t;|\s;| \*", text)[0]
            words = code.split()
            label = words.pop(0) if words and not code[:1].isspace() else None
            op = words[0].upper() if words else None
            operand = words[1] if len(words) > 1 else ""
            if op == "SECTION":
                section = operand
                b = re.match(r"code_b(\d+)$", section)
                bank = int(b.group(1)) if b else None
                continue
            if op == "EXPORT" and label:
                self.exported[label].append(unit)
            address = None
            if offset is not None and (unit, section) in loads:
                address = loads[unit, section] + int(offset, 16)
            self.lines.append(Line(unit, int(number), bank, function, section, address,
                                   len(data or "") // 2, label, op, operand))

    def resolve(self, name, unit):
        """(address, owning unit) of `name` as `unit` sees it, or None."""
        homes = self.symbols.get(name, {})
        if unit in homes:
            return homes[unit], unit
        for owner in self.exported.get(name, []):
            if owner in homes:
                return homes[owner], owner
        return None
