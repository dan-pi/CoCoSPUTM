#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""The AdLib driver overlay's native conversion (opll_player.asm: adlib_native)
against adlibsound.convert, on made-up sound resources, run by sim6809.

  python3 tests/coco3/test_adlib_native.py loom DRV_ADLIB.BIN
  python3 tests/coco3/test_adlib_native.py indy3 DRV_ADLIB.BIN
  python3 tests/coco3/test_adlib_native.py monkey DRV_ADLIB.BIN
(each from `make -f Makefile.coco3 GAME=... v3drivers`; the map file beside it)
"""
import os
import random
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "coco3"))
import adlibsound  # noqa: E402
import sim6809  # noqa: E402


def make_track(rng, channels):
    t = bytearray()
    run = None
    for _ in range(rng.randint(5, 400)):
        k = rng.random()
        if k < 0.55:
            st = 0x90 | rng.choice(channels)
            if st != run or rng.random() < 0.2:
                t.append(st)
                run = st
            t += bytes([rng.randint(30, 100), rng.randint(0, 127)])
        elif k < 0.7:
            st = 0x80 | rng.choice(channels)
            t.append(st)
            run = st
            t += bytes([rng.randint(30, 100), 0])
        elif k < 0.8:
            st = 0xC0 | rng.choice(channels)
            t.append(st)
            run = st
            t.append(rng.randint(0, 20))
        elif k < 0.85:
            st = 0xB0 | rng.choice(channels)
            t.append(st)
            run = st
            t += bytes([7, rng.randint(0, 127)])
        elif k < 0.92:
            t += bytes([0xFF, 0x51, 3, rng.choice([0, 1, 5, 30, 31, 32, 100, 600, 5000, 65535]) >> 8 & 0xFF, 7, 0])
            t[-3] = rng.randint(0, 255)
            t[-2] = rng.randint(0, 255)
            if rng.random() < 0.5:
                t[-3], t[-2] = 0, rng.choice([1, 20, 30, 31, 200])
            run = None
        else:
            t += bytes([0xF0, 2, 1, 2])
            run = None
        d = rng.randint(0, 300)
        t += bytes([0x80 | (d >> 7), d & 0x7F]) if d > 127 else bytes([d])
    t += bytes([0xFF, 0x2F, 0, 0])
    return bytes(t)


def make_block(rng):
    n = rng.randint(0, 8)
    chans = [rng.randint(1, 16) for _ in range(n)]
    if rng.random() < 0.2 and n:
        chans[0] = 0                       # (an unusable channel)
    patches = b"".join(bytes(rng.randint(0, 255) for _ in range(13)) + bytes([rng.randint(0, 5), 0, 0])
                       for _ in range(n))
    midi = [c - 1 for c in chans if c] or [0]
    track = make_track(rng, midi)
    a = bytearray(151)
    a[6] = 0x80
    a[7] = rng.randint(1, 255)
    a[8] = rng.choice([0, 1])
    struct.pack_into("<H", a, 9, rng.randint(0, 40))
    a[14] = n
    for i, c in enumerate(chans):
        a[15 + i] = c
    a[23:23 + 16 * n] = patches
    a += track
    struct.pack_into("<H", a, 0, len(a))
    return bytes(a), n


def symbols(mapfile):
    out = {}
    for ln in open(mapfile):
        m = re.match(r"Symbol: (\w+) \(.*\) = ([0-9A-Fa-f]+)", ln)
        if m:
            out[m.group(1)] = int(m.group(2), 16)
    return out


def main():
    game, binf = sys.argv[1], sys.argv[2]
    sym = symbols(binf + ".map")
    fmw = int(re.search(r"fm_write_AT EQU \$([0-9A-F]+)", open(os.path.join(os.path.dirname(binf), "ovl", "syms.inc")).read()).group(1), 16)
    code = open(binf, "rb").read()
    rng = random.Random(7)
    bad = 0
    runs = int(os.environ.get("RUNS", "300"))
    for it in range(runs):
        cpu = sim6809.CPU({fmw: lambda c: None})
        at = sym["ovl_start"]
        cpu.m[at:at + len(code)] = code
        a, n = make_block(rng)
        pc = rng.randint(2, 60)
        res = bytes(rng.randint(0, 255) for _ in range(pc))
        res = struct.pack("<H", pc + 2)[:2] + res[:pc - 2] if pc >= 2 else res
        res = struct.pack("<H", len(res)) + res[2:] if False else res
        res = bytearray(res)
        struct.pack_into("<H", res, 0, len(res))
        full = bytes(res) + a
        off = rng.choice([0, 100, 8000, 8100, 0x1F00])
        first = 0x30
        for i, b in enumerate(full):
            p = off + i
            cpu.blk(first + (p >> 13))[p & 0x1FFF] = b
        # B = 0: only ask; the block stays as it was
        cpu.a, cpu.b, cpu.x = first, 0, off
        before = {k: bytes(v) for k, v in cpu.blocks.items()}
        cpu.call(sym["adlib_native"])
        if cpu.a != 1 or before != {k: bytes(v) for k, v in cpu.blocks.items()}:
            bad += 1
            print(f"run {it}: the question changed something")
        # A = block, B = 1, X = offset
        cpu.a, cpu.b, cpu.x = first, 1, off
        cpu.call(sym["adlib_native"])
        ok = cpu.a == 1
        # the expected result
        want = adlibsound.convert(a, game)
        base = off + len(res) + 103
        got = bytes(cpu.blk(first + ((base + j) >> 13))[(base + j) & 0x1FFF] for j in range(len(want)))
        if not ok or got != want:
            bad += 1
            if bad <= 3:
                k = next((j for j in range(min(len(got), len(want))) if got[j] != want[j]), None)
                print(f"run {it}: n={n} ok={ok} first diff at {k}: got {got[:48].hex()} want {want[:48].hex()}")
                if k is not None and k >= 48:
                    print("   track diff", got[k - 4:k + 8].hex(), want[k - 4:k + 8].hex())
        # played again as it is
        cpu.a, cpu.b, cpu.x = first, 1, off
        cpu.call(sym["adlib_native"])
        got2 = bytes(cpu.blk(first + ((base + j) >> 13))[(base + j) & 0x1FFF] for j in range(len(want)))
        if cpu.a != 1 or got2 != got:
            bad += 1
            print(f"run {it}: second call changed it")
    cpu = sim6809.CPU({fmw: lambda c: None})
    cpu.m[at:at + len(code)] = code
    junk = struct.pack("<H", 40) + bytes(40) + struct.pack("<H", 60) + bytes([0, 0, 0, 0, 0, 0, 0x55]) + bytes(60)
    for i, b in enumerate(junk):
        cpu.blk(0x30)[i] = b
    cpu.a, cpu.b, cpu.x = 0x30, 0, 0
    cpu.call(sym["adlib_native"])
    if cpu.a != 0:
        bad += 1
        print("a non-music resource was taken for music")
    print(f"{game}: {runs} resources, {bad} bad")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
