#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""native_img.asm (v3_native_image_step) against a Python copy of the C step,
random RLE streams, random budgets, run by sim6809.

  python3 tests/coco3/test_native_img.py native_img.bin native_img.map
(lwasm -fobj + lwlink --format=raw, code at $4000)
"""
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sim6809  # noqa: E402
from test_actor_cel import symbols  # noqa: E402

F = dict(src=0, out=2, len=4, pos=6, rem=8, h=10, x=11, y=12, cnt=13, pair=14, ph=15, mode=16, col=17)


def ref_step(j, src, out, budget):
    if not budget:
        return 1 if j["rem"] else 2
    while j["rem"] and budget:
        if not j["cnt"]:
            if j["pos"] >= len(src):
                return 0
            op = src[j["pos"]]; j["pos"] += 1
            j["mode"] = (2 if op & 0x40 else 1) if op & 0x80 else 0
            j["cnt"] = (op & 0x3f) if j["mode"] else (op >> 4)
            j["col"] = op & 15; j["ph"] = 0
            if j["mode"] == 2:
                if j["pos"] >= len(src):
                    return 0
                j["pair"] = src[j["pos"]]; j["pos"] += 1
            if not j["cnt"]:
                if j["pos"] >= len(src):
                    return 0
                j["cnt"] = src[j["pos"]]; j["pos"] += 1
                if not j["cnt"]:
                    return 0
        at = j["y"] * 4 + (j["x"] >> 1)
        c = j["col"]
        if j["mode"] == 2:
            c = (j["pair"] & 15) if (j["ph"] & 1) else (j["pair"] >> 4)
        elif j["mode"] == 1:
            if not j["x"]:
                c = 0
            elif j["x"] & 1:
                c = out[at] >> 4
            else:
                c = out[at - 1] & 15
        if j["x"] & 1:
            out[at] = (out[at] & 0xf0) | c
        else:
            out[at] = c << 4
        j["cnt"] -= 1; j["rem"] -= 1; budget -= 1; j["ph"] = (j["ph"] + 1) & 255
        j["y"] += 1
        if j["y"] == j["h"]:
            j["y"] = 0; j["x"] += 1
    return 1 if j["rem"] else 2


def stream(rng, n):
    b = bytearray()
    for _ in range(n):
        k = rng.random()
        if k < .4:
            b.append((rng.randint(0, 15) << 4) | rng.randint(0, 15))
            if b[-1] < 16 and rng.random() < .5:
                b.append(rng.randint(1, 255))
        elif k < .7:
            b.append(0x80 | rng.randint(0, 63))
            if not b[-1] & 0x3f: b.append(rng.randint(1, 255))
        else:
            b.append(0xC0 | rng.randint(0, 63)); b.append(rng.randint(0, 255))
            if not b[-2] & 0x3f: b.append(rng.randint(1, 255))
    return bytes(b)


def main():
    sym = symbols(sys.argv[2])
    code = open(sys.argv[1], "rb").read()
    rng = random.Random(5)
    bad = 0
    N = 300
    for it in range(N):
        h = rng.choice([1, 2, 3, 5, 16, 40, rng.randint(1, 100)])
        src = stream(rng, rng.randint(1, 3 * h * 8))
        cpu = sim6809.CPU()
        cpu.m[0x4000:0x4000 + len(code)] = code
        sa, oa, ja = 0x5000, 0x6000, 0x7100
        cpu.m[sa:sa + len(src)] = src
        j = dict(pos=0, rem=h * 8, h=h, x=0, y=0, cnt=0, pair=0, ph=0, mode=0, col=0)
        out = bytearray(rng.randint(0, 255) for _ in range(h * 4 + 4))
        cpu.m[oa:oa + len(out)] = out
        def put():
            m = cpu.m
            m[ja:ja + 2] = bytes((sa >> 8, sa & 255)); m[ja + 2:ja + 4] = bytes((oa >> 8, oa & 255))
            m[ja + 4:ja + 6] = bytes((len(src) >> 8, len(src) & 255))
            m[ja + 6:ja + 8] = bytes((j["pos"] >> 8, j["pos"] & 255))
            m[ja + 8:ja + 10] = bytes((j["rem"] >> 8, j["rem"] & 255))
            for k, o in (("h", 10), ("x", 11), ("y", 12), ("cnt", 13), ("pair", 14), ("ph", 15), ("mode", 16), ("col", 17)):
                m[ja + o] = j[k]
        for step in range(400):
            put()
            budget = rng.choice([0, 1, 2, 7, 50, 300, 1600])
            a = 0x7000
            cpu.m[a:a + 2] = bytes((ja >> 8, ja & 255))
            cpu.m[a + 2:a + 4] = bytes((budget >> 8, budget & 255))
            cpu.s = a
            cpu.call(sym["_v3_native_image_step"])
            got = cpu.b
            want = ref_step(j, src, out, budget)
            if got != want or bytes(cpu.m[oa:oa + len(out)]) != bytes(out):
                bad += 1
                print("bad", it, step, h, budget, got, want, src.hex(), bytes(cpu.m[oa:oa+len(out)]).hex(), bytes(out).hex())
                break
            if want != 1:
                break
            for k, o in (("pos", 6),):
                pass
            # carry on from the sim's state for the next call
            m = cpu.m
            j["pos"] = m[ja + 6] << 8 | m[ja + 7]
            for k, o in (("x", 11), ("y", 12), ("cnt", 13), ("pair", 14), ("ph", 15), ("mode", 16), ("col", 17)):
                if m[ja + o] != j[k]:
                    print("field", k, it, step, m[ja + o], j[k]); bad += 1
            j["rem"] = m[ja + 8] << 8 | m[ja + 9]
            if bad: break
        if bad: break
    print(f"{N} streams, {bad} bad")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
