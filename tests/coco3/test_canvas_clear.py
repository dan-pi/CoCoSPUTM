#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""canvas_clear (actor_asm.asm, 6809 path) on lengths 0-2000 and odd offsets:
exactly the range cleared. Run by sim6809.

  python3 tests/coco3/test_canvas_clear.py NEW.bin NEW.map
(lwlink --format=raw of actor_asm.o (not v3) + stubs: code at $4000, bss at $6000)
"""
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sim6809  # noqa: E402
from test_actor_cel import symbols  # noqa: E402


def clear(binf, mapf, off, ln, canvas):
    sym = symbols(mapf)
    cpu = sim6809.CPU()
    code = open(binf, "rb").read()
    cpu.m[0x4000:0x4000 + len(code)] = code
    cpu.m[0x2000:0x2000 + len(canvas)] = canvas
    a = 0x7000
    for i, v in enumerate((off >> 8, off & 255, ln >> 8, ln & 255)):
        cpu.m[a + i] = v
    cpu.s = a
    cpu.call(sym["_canvas_clear"])
    return bytes(cpu.m[0x2000:0x2000 + len(canvas)]), cpu.steps


def main():
    rng = random.Random(2)
    bad = 0
    for it in range(400):
        ln = rng.choice([0, 1, 2, 3, 4, 5, 7, 8, 9, 31, 100, 1152, rng.randint(0, 2000)])
        off = rng.randint(0, 100)
        canvas = bytes(rng.randint(1, 255) for _ in range(off + ln + 8))
        got, _ = clear(sys.argv[1], sys.argv[2], off, ln, canvas)
        if got != canvas[:off] + bytes(ln) + canvas[off + ln:]:
            bad += 1
            print("bad", off, ln)
    print(f"400 clears, {bad} bad")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
