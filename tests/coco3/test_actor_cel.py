#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""actor_cel (actor_asm.asm) against an older build of the same routine, on random
costume cels, run by sim6809: the canvases must come out byte for byte the same.

  python3 tests/coco3/test_actor_cel.py OLD.bin OLD.map NEW.bin NEW.map
(each: lwlink --format=raw of actor_asm.o + a stub for _cpu_is_6309, map_save_all
and map_restore_all, code at $4000, bss at $6000)
"""
import random
import re
import sys
import os

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sim6809  # noqa: E402


def symbols(mapfile):
    out = {}
    for ln in open(mapfile):
        m = re.match(r"Symbol: (\w+) \(.*\) = ([0-9A-Fa-f]+)", ln)
        if m:
            out[m.group(1)] = int(m.group(2), 16)
    return out


def make_cel(rng, w, h):
    """A cel: 12 header bytes, then w columns of h pixels as RLE (a run may carry on
    into the next column): colour << 4 | length, or length 0 and a length byte (0 = 256)."""
    total = w * h
    d = bytearray([0, w, 0, h] + [0] * 8)
    left = total
    while left:
        col = rng.choice([0, 0, 1, 2, 5, 9, 15])
        mode = rng.random()
        if mode < 0.8:
            n = rng.randint(1, 15)
        elif mode < 0.9:
            n = rng.randint(16, 40)
        else:
            n = rng.randint(1, 300)
        n = min(n, left)
        left -= n
        while n:
            k = min(n, 15) if rng.random() < 0.7 else min(n, 256)
            if k <= 15 and rng.random() < 0.97:
                d.append(col << 4 | k)
            else:
                d += bytes([col << 4, k & 0xFF])
            n -= k
    return bytes(d)


def run(binf, mapf, cel, w, h, can_h, x, y, mirror, remap, canvas):
    sym = symbols(mapf)
    cpu = sim6809.CPU()
    code = open(binf, "rb").read()
    cpu.m[0x4000:0x4000 + len(code)] = code
    # the canvas: slots 1-2 are plain memory in the simulator ($2000-$5FFF)
    cpu.m[0x2000:0x2000 + len(canvas)] = canvas
    cel_at = 0x7800
    cpu.m[cel_at:cel_at + len(cel)] = cel
    rm = 0x7400
    cpu.m[rm:rm + 16] = bytes(remap)
    a = 0x7000
    for i, v in enumerate((0, 0, 0, can_h, 0, x, 0, y, cel_at >> 8, cel_at & 255, 0, mirror, rm >> 8, rm & 255)):
        cpu.m[a + 2 + i - 0] = v
    # arguments: canvas_off (2) canvas_h (2) x (2) y (2) cel (2) mirror (2) remap (2)
    args = [0, 0, 0, can_h, 0, x, 0, y, cel_at >> 8, cel_at & 255, 0, mirror, rm >> 8, rm & 255]
    for i, v in enumerate(args):
        cpu.m[a + i] = v
    cpu.s = a
    cpu.call(sym["_actor_cel"])
    return bytes(cpu.m[0x2000:0x2000 + len(canvas)]), cpu.steps


def main():
    ob, om, nb, nm = sys.argv[1:5]
    rng = random.Random(3)
    bad = 0
    so = sn = 0
    runs = int(os.environ.get("RUNS", "300"))
    for it in range(runs):
        w, h = rng.randint(1, 40), rng.randint(1, 60)
        can_h = h + rng.randint(0, 8)
        x, y = rng.randint(0, 6), rng.randint(0, can_h - h)
        mirror = rng.choice([0, 1])
        cols = w + x
        if cols * can_h > 0x3000:
            continue
        remap = [0] + [rng.randint(1, 15) for _ in range(15)]
        cel = make_cel(rng, w, h)
        canvas = bytes(rng.randint(0, 255) for _ in range((cols + 1) * can_h))
        a, s1 = run(ob, om, cel, w, h, can_h, x, y, mirror, remap, canvas)
        b, s2 = run(nb, nm, cel, w, h, can_h, x, y, mirror, remap, canvas)
        so += s1
        sn += s2
        if a != b:
            bad += 1
            if bad <= 3:
                k = next(j for j in range(len(a)) if a[j] != b[j])
                print(f"run {it}: {w}x{h} mirror {mirror} differs at {k}: {a[k]:02x} vs {b[k]:02x}")
    print(f"{runs} cels, {bad} differ; instructions {so} -> {sn} ({100 * sn / so:.0f}%)")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
