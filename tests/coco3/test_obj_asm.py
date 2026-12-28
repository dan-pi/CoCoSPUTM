#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""obj_asm.asm (composite object strip, object mask apply) against Python copies
of the C they replaced, random slots, y (clipped both ends), heights, transparency.

  python3 tests/coco3/test_obj_asm.py obj.bin obj.map
(lwasm -fobj, lwlink --format=raw with a script 'section code load 4000')
"""
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sim6809  # noqa: E402
from test_actor_cel import symbols  # noqa: E402


def ref_comp(blocks, slot, y, h, image, t):
    if slot >= 48 or (t > 15 and t != 255):
        return
    for row in range(h):
        sy = y + row
        if 0 <= sy < 200:
            if sy < 128:
                blk = 0x0E + (slot >> 4); at = (slot & 15) * 512 + sy * 4
            else:
                blk = 0x11 + (slot >= 28); at = (slot - 28 if slot >= 28 else slot) * 288 + (sy - 128) * 4
            for b in range(4):
                v = image[row * 4 + b]
                if t != 255:
                    old = blocks[blk][at]
                    if (v >> 4) == t: v = (v & 15) | (old & 0xf0)
                    if (v & 15) == t: v = (v & 0xf0) | (old & 15)
                blocks[blk][at] = v
                at += 1


def w16(m, a, v):
    m[a] = (v >> 8) & 255; m[a + 1] = v & 255


def main():
    sym = symbols(sys.argv[2]); code = open(sys.argv[1], "rb").read()
    rng = random.Random(9); bad = 0; N = 600
    for it in range(N):
        cpu = sim6809.CPU(); cpu.m[0x4000:0x4000 + len(code)] = code
        slot = rng.choice([0, 1, 15, 16, 27, 28, 47, rng.randint(0, 47)])
        y = rng.choice([-300, -100, -5, -1, 0, 1, 100, 127, 128, 150, 199, 200, 250, rng.randint(-120, 230)])
        h = rng.choice([0, 1, 5, 64, 100, 128, 200, rng.randint(1, 200)])
        t = rng.choice([255, 255, 0, 3, 15, 16, rng.randint(0, 15)])
        image = bytes(rng.choice([0x00, 0x33, 0x3F, 0xF3, rng.randint(0, 255)]) for _ in range(h * 4 + 4))
        cpu.m[0x5000:0x5000 + len(image)] = image
        blocks = {}
        for b in range(0x0E, 0x13):
            blk = cpu.blk(b); data = bytes(rng.randint(0, 255) for _ in range(len(blk)))
            blk[:] = data; blocks[b] = bytearray(data)
        a = 0x7000
        cpu.m[a:a + 2] = bytes((0, slot)); w16(cpu.m, a + 2, y & 0xffff)
        cpu.m[a + 4:a + 6] = bytes((0, h)); w16(cpu.m, a + 6, 0x5000); cpu.m[a + 8:a + 10] = bytes((0, t))
        cpu.s = a - 0; cpu.slot[5] = 7
        cpu.call(sym["_v3_composite_object_strip"])
        ok = cpu.b == (0 if (slot >= 48 or (t > 15 and t != 255)) else 1)
        ref_comp(blocks, slot, y, h, image, t)
        for b in blocks:
            if bytes(cpu.blk(b)) != bytes(blocks[b]):
                ok = False
        if cpu.slot[5] != 7: ok = False
        if not ok:
            bad += 1; print("bad comp", slot, y, h, t)
            if bad > 5: break
    # the mask
    for it in range(N):
        cpu = sim6809.CPU(); cpu.m[0x4000:0x4000 + len(code)] = code
        strip = rng.choice([-1, 0, 5, 39, 40, 41, rng.randint(-3, 44)])
        y = rng.choice([-300, -5, 0, 1, 100, 199, 200, rng.randint(-120, 230)])
        h = rng.choice([0, 1, 5, 64, 200, rng.randint(1, 200)])
        orr = rng.randint(0, 1)
        mask = bytes(rng.randint(0, 255) for _ in range(h + 2))
        cpu.m[0x5000:0x5000 + len(mask)] = mask
        for i in range(0x8000, 0xA000): cpu.m[i] = rng.randint(0, 255)
        ref = bytearray(cpu.m[0x8000:0xA000])
        if h and 0 <= strip < 40:
            for row in range(h):
                sy = y + row
                if 0 <= sy < 200:
                    at = strip * 200 + sy; v = mask[row]
                    if orr: v |= ref[at]
                    ref[at] = v
        a = 0x7000
        w16(cpu.m, a, strip & 0xffff); w16(cpu.m, a + 2, y & 0xffff); cpu.m[a + 4:a + 6] = bytes((0, h))
        w16(cpu.m, a + 6, 0x5000); cpu.m[a + 8:a + 10] = bytes((0, orr)); cpu.s = a
        # (window $8000 is block-mapped in the sim: use slot 4 memory as the sim's plain RAM)
        cpu.call(sym["_v3_object_mask_apply"])
        if cpu.b != 1 or bytes(cpu.m[0x8000:0xA000]) != bytes(ref):
            bad += 1; print("bad mask", strip, y, h, orr)
            if bad > 5: break
    print(f"{2*N} cases, {bad} bad")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
