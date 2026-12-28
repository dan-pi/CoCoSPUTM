#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""mask_dec.asm (v3_native_mask) against a Python copy of the C function,
random good and broken streams, run by sim6809.

  python3 tests/coco3/test_mask_dec.py mask_dec.bin mask_dec.map
(lwasm -fobj + lwlink --format=raw, code at $4000)
"""
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sim6809  # noqa: E402
from test_actor_cel import symbols  # noqa: E402


def ref(src, height):
    pos, y, out = 0, 0, bytearray(height)
    if not height:
        return 0, out
    while y < height:
        if pos >= len(src):
            return 0, out
        op = src[pos]; pos += 1
        count = op & 0x7f
        if not count:
            return 0, out
        value = 0
        if op & 0x80:
            if pos >= len(src):
                return 0, out
            value = src[pos]; pos += 1
        while count and y < height:
            if not op & 0x80:
                if pos >= len(src):
                    return 0, out
                value = src[pos]; pos += 1
            out[y] = value; y += 1; count -= 1
    return pos, out


def main():
    sym = symbols(sys.argv[2])
    code = open(sys.argv[1], "rb").read()
    rng = random.Random(9)
    bad = 0
    N = 3000
    for it in range(N):
        h = rng.choice([0, 1, 2, 7, 40, 128, 255, rng.randint(1, 255)])
        src = bytearray()
        for _ in range(rng.randint(0, 300)):
            k = rng.random()
            if k < .45:
                n = rng.randint(1, 127); src.append(n); src += bytes(rng.randint(0, 255) for _ in range(n))
            elif k < .95:
                src.append(0x80 | rng.randint(1, 127)); src.append(rng.randint(0, 255))
            else:
                src.append(rng.choice([0, 0x80]))      # a zero count: broken
        if rng.random() < .3 and src:
            del src[rng.randint(0, len(src) - 1):]     # cut short
        cpu = sim6809.CPU()
        cpu.m[0x4000:0x4000 + len(code)] = code
        sa, oa, a = 0x5000, 0x6000, 0x7000
        cpu.m[sa:sa + len(src)] = src
        cpu.m[oa:oa + 256] = bytes([0xAA]) * 256
        for i, v in enumerate((sa, len(src), h, oa)):
            cpu.m[a + 2 * i:a + 2 * i + 2] = bytes((v >> 8, v & 255))
        cpu.s = a
        cpu.call(sym["_v3_native_mask"])
        got = cpu.d
        want, out = ref(bytes(src), h)
        gotout = bytes(cpu.m[oa:oa + h])
        if got != want or (want and gotout != bytes(out)) or bytes(cpu.m[oa + h:oa + 256]) != bytes([0xAA]) * (256 - h):
            bad += 1
            print("bad", it, h, got, want, bytes(src).hex()[:80])
            break
    print(f"{N} streams, {bad} bad")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
