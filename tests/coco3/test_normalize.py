#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""res_normalize.asm (v2_normalize, v3_normalize) against mkgamedisks.py's
conversion, run by sim6809 on made-up resources, and on real ones if given.

  python3 tests/coco3/test_normalize.py [game_dir ...]
(needs lwasm and lwlink; game_dir: a Loom or Indy3 NN.LFL folder, or
gameconv.py's output for Maniac Mansion or Zak)
"""
import os
import pathlib
import random
import struct
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(ROOT / "tools" / "coco3"))
import sim6809  # noqa: E402
import gameconv  # noqa: E402
import mkgamedisks  # noqa: E402
from mkgamedisks import costume_words  # noqa: E402
from test_actor_cel import symbols  # noqa: E402

ORG, ROOM = 0x4000, 0x3F00


class CPU(sim6809.CPU):
    """With the MMU's slots 4-6 ($8000-$DFFF)."""

    def __init__(self):
        super().__init__()
        self.slot = {4: 0x35, 5: 0x36, 6: 0x37}

    def rd(self, a):
        a &= 0xFFFF
        if 0x8000 <= a < 0xE000:
            return self.blk(self.slot[a >> 13])[a & 0x1FFF]
        if 0xFFA4 <= a <= 0xFFA6:
            return self.slot[a - 0xFFA0]
        return self.m[a]

    def wr(self, a, v):
        a &= 0xFFFF
        if 0x8000 <= a < 0xE000:
            self.blk(self.slot[a >> 13])[a & 0x1FFF] = v & 0xFF
        elif 0xFFA4 <= a <= 0xFFA6:
            self.slot[a - 0xFFA0] = v & 0x3F
        else:
            self.m[a] = v & 0xFF


def build(tmp, v3):
    stub = tmp / "stub.asm"
    stub.write_text("        SECTION code\n_v3_room_normalize EXPORT\n"
                    "_v3_room_normalize RTS\n        ENDSECTION\n")
    objs = []
    for src in (ROOT / "src/platform/coco3/res_normalize.asm",) + ((stub,) if v3 else ()):
        obj = tmp / (src.stem + (".v3.o" if v3 else ".o"))
        subprocess.check_call(["lwasm", "-fobj"] + (["--define=SCUMM_V3=1"] if v3 else []) +
                              ["-o", obj, src])
        objs.append(obj)
    script = tmp / "link"
    script.write_text("section code load %04x\n" % ORG)
    subprocess.check_call(["lwlink", "--format=raw", "--script=%s" % script,
                           "--map=%s" % (tmp / "map"), "-o", tmp / "bin"] + objs)
    return (tmp / "bin").read_bytes(), symbols(tmp / "map")["_v3_normalize" if v3 else "_v2_normalize"]


def run(code, entry, data, block, offset, length=None, kind=1):
    cpu = CPU()
    cpu.m[ORG:ORG + len(code)] = code
    before = bytearray(b"\xEE" * 0x10000)
    before[offset:offset + len(data)] = data
    for i in range(8):
        cpu.blk(block + i)[:] = before[i * 0x2000:(i + 1) * 0x2000]
    args = (block, offset, len(data) if length is None else length, kind)
    cpu.s = 0x1F00
    cpu.m[cpu.s:cpu.s + 8] = struct.pack(">4H", *args)
    cpu.u, cpu.y = 0x1234, 0x5678
    cpu.call(entry)
    assert (cpu.u, cpu.y, cpu.s) == (0x1234, 0x5678, 0x1F00), "registers"
    assert cpu.slot == {4: 0x35, 5: 0x36, 6: 0x37}, "slots not restored"
    after = b"".join(cpu.blk(block + i) for i in range(8))
    return cpu.b, bytes(before), after


def expected(before, data, offset):
    out = bytearray(before)
    for o in costume_words(data):
        out[offset + o:offset + o + 2] = data[o:o + 2][::-1]
    return bytes(out)


def made_up(rng, size):
    """A costume: header, animations, level tables, then cels they share."""
    n_anim = rng.randint(1, 60)
    pos = 41 + 2 * n_anim
    d = bytearray(rng.randbytes(size))
    d[4], d[5] = n_anim - 1, rng.choice([0x58, 0x59])

    def put(o, v):
        d[o:o + 2] = struct.pack("<H", v)

    put(0, size)
    anims = []
    for _ in range(rng.randint(1, 8)):
        anims.append(pos)
        pos += rng.randint(2, 20)
    for i in range(n_anim):
        put(41 + 2 * i, rng.choice(anims + [0]))
    tables, entries = [], []
    for _ in range(rng.randint(1, 16)):
        n = rng.randint(1, 8 if size < 2000 else 30)
        tables.append(pos)
        entries += [pos + 2 * i for i in range(n)]
        pos += 2 * n
    for i in range(16):
        put(9 + 2 * i, tables[i] if i < len(tables) else rng.choice(tables))
    cels = []
    while pos + 12 < size and len(cels) < 200:
        cels.append(pos)
        pos += rng.randint(12, max(12, (size - pos) // 8))
    for k, o in enumerate(entries):
        put(o, cels[0] if not k else rng.choice(cels + [0]))
    return bytes(d)


def made_up_room(rng, size):
    d = bytearray(rng.randbytes(size))
    d[0:2] = struct.pack("<H", size)
    if size > 28:                                   # (not the short scripts)
        d[20] = rng.choice([n for n in (0, 1, 7, 60) if 28 + 4 * n <= size])
    return bytes(d)


def v2_resources(folder):
    """(kind, bytes) of every resource gameconv.py's output holds."""
    out, *_ = mkgamedisks.collect(folder, preconverted=False)
    for kind, _rid, chunk, _room in out:
        if kind in ("room", "costume", "script") and len(chunk) > 2:
            data = gameconv.deobfuscate(chunk)
            if len(data) == struct.unpack_from("<H", data)[0]:     # (not the object table)
                yield ("room", "costume", "script").index(kind), data


def v2_cases(rng, folders):
    cases = [(1, made_up(rng, rng.choice([600, 2000, 9000, 20000, 34000]))) for _ in range(12)]
    cases += [(0, made_up_room(rng, rng.choice([300, 8192, 20000]))) for _ in range(12)]
    cases += [(2, made_up_room(rng, rng.choice([5, 300, 8192, 9001]))) for _ in range(8)]
    for folder in folders:
        cases += list(v2_resources(folder))
    return cases


def v2_check(code, entry, rng, folders):
    convert = (mkgamedisks.big_endian_room, mkgamedisks.big_endian_costume,
               mkgamedisks.big_endian_size_only)
    bad = 0
    cases = v2_cases(rng, folders)
    for it, (kind, data) in enumerate(cases):
        offset = rng.choice([0, 0x100 * rng.randrange(32), 0x1F00])
        ok, before, after = run(code, entry, gameconv.deobfuscate(data), 0x22, offset, kind=kind)
        want = bytearray(before)
        want[offset:offset + len(data)] = convert[kind](data)
        if ok != 1 or after != bytes(want):
            bad += 1
            print("v2 case %d (kind %d, %d bytes at %04x) differs" % (it, kind, len(data), offset))
    print("v2: %d resources, %d failures" % (len(cases), bad))
    return bad


def lfl_costumes(folder):
    files = {int(p.name[:2]): bytes(b ^ 0xFF for b in p.read_bytes())
             for p in pathlib.Path(folder).iterdir()
             if p.name[:2].isdigit() and p.name[2:].lower() == ".lfl"}
    index = files[0]
    at = 4 + 4 * struct.unpack_from("<H", index, 2)[0]
    for _ in ("rooms", "costumes"):
        n = index[at]
        rooms = index[at + 1:at + 1 + n]
        offsets = struct.unpack_from("<%dH" % n, index, at + 1 + n)
        at += 1 + 3 * n
    for room, off in sorted(set(zip(rooms, offsets))):
        if room in files and room and off + 2 <= len(files[room]):
            size = struct.unpack_from("<H", files[room], off)[0]
            data = files[room][off:off + size]
            if len(data) == size >= 41 and data[5] & 0x7F in (0x58, 0x59):
                yield data


def main():
    rng = random.Random(3)
    bad = 0
    v2 = [f for f in sys.argv[1:] if os.path.isdir(os.path.join(f, "rooms"))]
    v3 = [f for f in sys.argv[1:] if f not in v2]
    with tempfile.TemporaryDirectory() as tmp:
        code, entry = build(pathlib.Path(tmp), False)
        bad += v2_check(code, entry, rng, v2)
        code, entry = build(pathlib.Path(tmp), True)
        cases = [made_up(rng, rng.choice([600, 2000, 9000, 20000, 34000]))
                 for _ in range(40)]
        for folder in v3:
            cases += list(lfl_costumes(folder))
        for it, data in enumerate(cases):
            offset = rng.choice([0, 0x100 * rng.randrange(32), 0x1F00])
            ok, before, after = run(code, entry, data, 0x22, offset)
            if ok != 1 or after != expected(before, data, offset):
                bad += 1
                print("case %d (%d bytes at %04x) differs" % (it, len(data), offset))
        # a wrong size or format, and other kinds, write nothing
        data = cases[0]
        for label, args, want in (
                ("size", dict(length=len(data) - 1), 0),
                ("short", dict(length=40), 0),
                ("kind", dict(kind=3), 1)):
            ok, before, after = run(code, entry, data, 0x22, 0x100, **args)
            if ok != want or after != before:
                bad += 1
                print(label, "check failed")
        wrong = data[:5] + b"\x11" + data[6:]
        ok, before, after = run(code, entry, wrong, 0x22, 0)
        if ok != 0 or after != before:
            bad += 1
            print("format check failed")
    print("v3: %d costumes; %d failures in all" % (len(cases), bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
