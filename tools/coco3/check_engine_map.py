#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Validate every linked CoCo engine section, including uninitialised RAM.

The linker permits overlapping bank load addresses and does not know the
MMU window limits. A successful link alone therefore does not imply fit.
"""
import re
import sys


DATA_SECTIONS = {
    "constructors_start", "constructors", "constructors_end",
    "destructors_start", "destructors", "destructors_end",
    "initgl_start", "initgl", "initgl_end", "rodata", "rwdata", "bss", "program_end",
}


def validate_sections(sections):
    """Return {region: (used, capacity, free)} or reject an invalid layout."""
    regions = {}
    for name, address, length in sections:
        if name in ("start", "code"):
            region, lower, upper = "fixed code", 0x6000, 0x8000
        elif name in ("code_lo", "bss_lo"):
            region, lower, upper = "low code/data", 0x0600, 0x2000
        elif name in DATA_SECTIONS:
            region, lower, upper = "fixed data", 0xE000, 0xFE00
        elif re.fullmatch(r"code_b\d+", name):
            region, lower, upper = name, 0x2000, 0x6000
        else:
            raise ValueError(f"unrecognised engine section {name}")
        end = address + length
        if address < lower or end > upper or address > upper or length < 0:
            raise ValueError(f"{name}: ${address:04X}-${end:04X} exceeds "
                             f"{region} window ${lower:04X}-${upper:04X}")
        previous = regions.get(region, (0, upper - lower, upper - lower))
        used = max(previous[0], end - lower)
        regions[region] = (used, upper - lower, upper - lower - used)
    if not regions:
        raise ValueError("no engine sections found in link map")
    return regions


def check_map(path):
    sections = []
    with open(path) as source:
        for line in source:
            match = re.match(r"Section: (\S+) \(.*\) load at ([0-9A-F]+), length ([0-9A-F]+)", line)
            if match:
                sections.append((match[1], int(match[2], 16), int(match[3], 16)))
    return validate_sections(sections)


def main():
    if len(sys.argv) != 2:
        print("usage: check_engine_map.py engine.map", file=sys.stderr)
        return 2
    try:
        regions = check_map(sys.argv[1])
    except (OSError, ValueError) as error:
        print(f"engine memory check failed: {error}", file=sys.stderr)
        return 1
    for region, (used, capacity, free) in sorted(regions.items()):
        print(f"{region:14s}: {used:5d}/{capacity:5d} bytes, {free:5d} free")
    return 0


if __name__ == "__main__":
    sys.exit(main())
