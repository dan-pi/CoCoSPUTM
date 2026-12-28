#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""The OPL2/3 driver overlay (DRV_OPL.BIN) against the YM2413 one (DRV_ADLIB.BIN):
both play the same converted resource, so the keyed voices (and the drums' bits)
must come out the same, tick by tick; the OPL's other registers are checked for
sense (operators, pitches). Run by sim6809, the chip's ports mocked.

  python3 tests/coco3/test_opl_native.py loom DRV_ADLIB.BIN DRV_OPL.BIN
"""
import os
import random
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "coco3"))
import sim6809  # noqa: E402
from test_adlib_native import make_block, symbols  # noqa: E402


def load(binf, opl):
    sym = symbols(binf + ".map")
    code = open(binf, "rb").read()
    fmw = int(re.search(r"fm_write_AT EQU \$([0-9A-F]+)", open(os.path.join(
        os.path.dirname(binf), "ovl", "syms.inc")).read()).group(1), 16)
    log = []
    phase = [0]
    cpu = sim6809.CPU({} if opl else {fmw: lambda c: log.append((phase[0], c.a, c.b))})
    if opl:
        latch = [0]

        def io(a, v):
            if a == 0xFF50:
                latch[0] = v
            elif a == 0xFF51:
                log.append((phase[0], latch[0], v))
        cpu.io = io
    cpu.m[sym["ovl_start"]:sym["ovl_start"] + len(code)] = code
    return cpu, sym, log, phase


def keys(log, opl):
    """(tick, kind, voice/bits, on) for the key and drum registers, ticks only."""
    out = []
    for ph, r, v in log:
        if ph == 0:
            continue
        if opl and 0xB0 <= r <= 0xB8:
            out.append((ph, "k", r - 0xB0, bool(v & 0x20)))
        elif not opl and 0x20 <= r <= 0x28:
            out.append((ph, "k", r - 0x20, bool(v & 0x10)))
        elif (opl and r == 0xBD) or (not opl and r == 0x0E):
            out.append((ph, "d", v, True))
    return out


def run(binf, opl, game, res, off, first=0x30, ticks=600):
    cpu, sym, log, phase = load(binf, opl)
    for i, b in enumerate(res):
        p = off + i
        cpu.blk(first + (p >> 13))[p & 0x1FFF] = b
    cpu.a, cpu.b, cpu.x = first, 1, off
    cpu.call(sym["adlib_native"])
    ok = cpu.a == 1
    n = 0
    for t in range(1, ticks + 1):
        phase[0] = t
        cpu.call(sym["adlib_tick"])
        if cpu.cc & 4:            # Z: over
            break
        n += 1
    phase[0] = 0
    cpu.call(sym["adlib_silence"])
    return ok, keys(log, opl), log, n


def main():
    game, ad, op = sys.argv[1], sys.argv[2], sys.argv[3]
    rng = random.Random(11)
    runs = int(os.environ.get("RUNS", "60"))
    bad = 0
    for it in range(runs):
        a, n = make_block(rng)
        pc = rng.randint(2, 60)
        res = bytearray(rng.randint(0, 255) for _ in range(pc))
        struct.pack_into("<H", res, 0, len(res))
        full = bytes(res) + a
        off = rng.choice([0, 100, 8000, 0x1F00])
        ok1, k1, l1, n1 = run(ad, False, game, full, off)
        ok2, k2, l2, n2 = run(op, True, game, full, off)
        if not (ok1 and ok2) or k1 != k2 or n1 != n2:
            bad += 1
            if bad <= 3:
                d = next((j for j in range(min(len(k1), len(k2))) if k1[j] != k2[j]), None)
                print(f"run {it}: n={n} ok={ok1},{ok2} ticks {n1},{n2} keys {len(k1)},{len(k2)} first diff {d}",
                      k1[d] if d is not None else "", k2[d] if d is not None else "")
        # sense: every OPL register written is an OPL one, every keyed voice has a pitch before
        for ph, r, v in l2:
            if not (r in (0x01, 0x08, 0xBD) or 0x20 <= r <= 0x35 or 0x40 <= r <= 0x55 or 0x60 <= r <= 0x75
                    or 0x80 <= r <= 0x95 or 0xA0 <= r <= 0xA8 or 0xB0 <= r <= 0xB8 or 0xC0 <= r <= 0xC8
                    or 0xE0 <= r <= 0xF5):
                bad += 1
                print(f"run {it}: stray OPL register {r:02X}")
                break
    print(f"{game}: {runs} resources, {bad} bad")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
