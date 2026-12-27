#!/usr/bin/env python3
"""The floppy routines (src/platform/coco3/fdc_asm.asm) on a small model of the
WD1773 and a drive: runs of sectors come in right, the head steps fast in a
drive that can, and in one that can't the read falls back to the slow rate.
Needs lwasm and lwlink; no game files.

    python3 tests/coco3/test_fdc.py

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""
import os
import random
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sim6809  # noqa: E402

SOURCE = os.path.join(HERE, "..", "..", "src", "platform", "coco3", "fdc_asm.asm")
STUB = """        SECTION code
_cpu_is_6309    EXPORT
_cpu_is_6309    FCB     0
        ENDSECTION
"""


def build(tmp, tracks):
    stub = os.path.join(tmp, "stub.asm")
    with open(stub, "w") as f:
        f.write(STUB)
    script = os.path.join(tmp, "ld")
    with open(script, "w") as f:
        f.write("section code load 2000\nsection bss\n")
    objs = []
    for name, path in (("fdc", SOURCE), ("stub", stub)):
        objs.append(os.path.join(tmp, name + ".o"))
        subprocess.check_call(["lwasm", "--format=obj", f"--define=DISK_TRACKS={tracks}",
                               "-o", objs[-1], path])
    out = os.path.join(tmp, "out")
    subprocess.check_call(["lwlink", "--format=raw", "--script=" + script, "--map=" + out + ".map",
                           "-o", out] + objs)
    with open(out + ".map") as f:
        sym = {m[1]: int(m[2], 16) for m in re.finditer(r"Symbol: (\w+) \(.*\) = (\w+)", f.read())}
    with open(out, "rb") as f:
        return f.read(), sym


class Machine:
    """fastest: the least step time, in ms, at which the drive's head follows."""

    def __init__(self, code, sym, fastest):
        self.sym, self.fastest = sym, fastest
        self.cpu = c = sim6809.CPU()
        c.m[0x2000:0x2000 + len(code)] = code
        self.trk = self.sec = self.dat = self.dsk = 0
        self.head, self.status, self.data = 7, 0, None
        self.seeks = []
        rd, wr = c.rd, c.wr

        def read(a):
            if 0x8000 <= a < 0xA000:               # MMU slot 4
                return c.blk(c.m[0xFFA4])[a & 0x1FFF]
            return self.read(a) if 0xFF40 <= a <= 0xFF4B else rd(a)

        def write(a, v):
            if 0x8000 <= a < 0xA000:
                c.blk(c.m[0xFFA4])[a & 0x1FFF] = v & 0xFF
            elif 0xFF40 <= a <= 0xFF4B:
                self.write(a, v)
            else:
                wr(a, v)
        c.rd, c.wr = read, write

    @staticmethod
    def sector(track, side, n):
        return random.Random(track * 1000 + side * 100 + n).randbytes(256)

    def write(self, a, v):
        if a == 0xFF40:
            self.dsk = v
        elif a == 0xFF49:
            self.trk = v
        elif a == 0xFF4A:
            self.sec = v
        elif a == 0xFF4B:
            self.dat = v
        elif a == 0xFF48:
            self.command(v)

    def command(self, v):
        self.status = 0
        ms = (6, 12, 20, 30)[v & 3]
        if v & 0xF0 == 0:
            self.head = self.trk = 0
        elif v & 0xF0 == 0x10:
            steps = self.dat - self.trk
            if ms < self.fastest:              # (it only follows some)
                steps = int(steps / 2)
            self.head = max(0, self.head + steps)
            self.trk = self.dat
            self.seeks.append(ms)
        elif v & 0xF0 == 0x80:
            side = 1 if self.dsk & 0x40 else 0
            if self.head != self.trk or not 1 <= self.sec <= 18:
                self.data, self.status = b"", 0x10
            else:
                self.data = self.sector(self.trk, side, self.sec)

    def read(self, a):
        if a == 0xFF48:
            return self.status
        if a == 0xFF4B:
            if self.data:
                v, self.data = self.data[0], self.data[1:]
                return v
            # INTRQ: the NMI, once this instruction is done (its byte is lost)
            c = self.cpu
            c.pc = 0xFEFD
        return 0

    def call(self, name, *args):
        c = self.cpu
        c.s = 0x1F00
        for v in reversed(args):
            c.s -= 2
            c.wr16(c.s, v)
        c.call(self.sym[name])
        return c.b


def main():
    bad = 0
    with tempfile.TemporaryDirectory() as tmp:
        for tracks, fastest, want in ((80, 3, {6}), (80, 6, {6}), (80, 20, {6, 30}), (40, 20, {30}),
                                      (40, 6, {30})):
            code, sym = build(tmp, tracks)
            m, rng = Machine(code, sym, fastest), random.Random(3)
            m.call("_fdc_init")
            ok = True
            for _ in range(12):
                track, side = rng.randrange(tracks), rng.randrange(2)
                first = rng.randint(1, 18)
                count = rng.randint(1, 19 - first)
                offset = rng.randrange(32) << 8
                st = m.call("_fdc_read_run", track, side, first, count, 0x30, offset)
                got = b"".join(bytes(m.cpu.blk(0x30 + (offset + i * 256 >> 13))
                                     [offset + i * 256 & 0x1FFF:(offset + i * 256 & 0x1FFF) + 256])
                               for i in range(count))
                ok &= st == 0 and got == b"".join(m.sector(track, side, first + i) for i in range(count))
            ok &= set(m.seeks) == want and m.seeks.count(6) <= (1 if fastest > 6 else 99)
            print("ok  " if ok else "FAIL", f"{tracks} tracks, a drive that steps in {fastest} ms:",
                  "steps", " ".join(f"{s} ms x{m.seeks.count(s)}" for s in sorted(set(m.seeks))))
            bad += not ok
    print(f"{bad} failure(s)")
    return bad > 0


if __name__ == "__main__":
    sys.exit(main())
