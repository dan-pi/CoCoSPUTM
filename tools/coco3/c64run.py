#!/usr/bin/env python3
"""SPUTM-CoCo - run the C64 version's own 6502 sound driver in py65

The reference for the 6809 translation (sid6502.py): the game's driver
from its engine file and its music code resource, with the sounds where
the engine's resource tables point, called the way the engine calls it.
Maniac Mansion: $65EA music, $664D effects, the IRQ's $1836 tick. Zak:
$57BC startSound, $57A5 startMusic, the IRQ's $1345 tick. Needs py65
(pip install py65) and the player's own disks.

  python3 c64run.py DISK1.d64 DISK2.d64 ID [ID ...] [--engine-disk ZAK1A.d64]

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import c64data  # noqa: E402

RES_HI, RES_LO = 0x78E7, 0x792D
CHAN_BUFFERS = {3: 0x53CD, 4: 0x53FA, 5: 0x5427}   # (the engine's init, MM1 $04D9)


class Driver:
    def __init__(self, game, first=(), engine=None):
        from py65.devices.mpu6502 import MPU
        from py65.memory import ObservableMemory
        self.mem = ObservableMemory()
        self.mpu = MPU(memory=self.mem)
        prg = engine or c64data.cbm_file(game.disks[1], self.ENGINE)
        for i, b in enumerate(prg[2:]):
            self.mem[0x400 + i] = b
        self.log = []
        self.mem.subscribe_to_write(range(0xD400, 0xD419), self._sid)
        self.addr = dict(self.CHAN_BUFFERS)
        for i, a in list(self.CHAN_BUFFERS.items()) + list(self.FIXED.items()):
            self.mem[self.RES_HI + i] = a >> 8
            self.mem[self.RES_LO + i] = a & 0xFF
        for i, a in self.FIXED.items():
            s = game.sound(i)
            for k, b in enumerate(s):
                self.mem[a + k] = b
            self.addr[i] = a
        # the sounds in free RAM, those asked for first (not all fit)
        regions = [list(r) for r in self.FREE]
        order = sorted(range(len(game.sounds)), key=lambda i: (i not in set(first) | {1}, i))
        for i in order:
            s = game.sound(i)
            if not s or i in self.addr:
                continue
            s = s + bytes(c64data.BLOB_PAD)
            reg = next((r for r in regions if r[0] + len(s) <= r[1]), None)
            if reg is None:
                continue
            at = reg[0]
            reg[0] += len(s)
            for k, b in enumerate(s):
                self.mem[at + k] = b
            self.addr[i] = at
            self.mem[self.RES_HI + i] = at >> 8
            self.mem[self.RES_LO + i] = at & 0xFF

    def _sid(self, addr, value):
        self.log.append((addr - 0xD400, value))

    def call(self, pc, a=0, limit=3_000_000):
        mpu = self.mpu
        mpu.sp = 0xFF
        self.mem[0x1FF] = 0x02              # returns to $0300
        self.mem[0x1FE] = 0xFF
        mpu.sp = 0xFD
        mpu.a = a & 0xFF
        mpu.pc = pc
        n = 0
        while mpu.pc != 0x0300:
            mpu.step()
            n += 1
            if n > limit:
                raise RuntimeError(f"${pc:04X} did not return")
        return n

    def take(self):
        out, self.log = self.log, []
        return out


class MMDriver(Driver):
    ENGINE = "MM1"
    RES_HI, RES_LO = RES_HI, RES_LO
    CHAN_BUFFERS = CHAN_BUFFERS
    FIXED = {}
    FREE = [(0x9C00, 0xD000), (0xE000, 0xFE60)]

    def init(self):
        for r, v in ((4, 8), (11, 8), (18, 8), (4, 0), (11, 0), (18, 0)):
            self.mem[0xD400 + r] = v
        self.call(0x48D8)                   # resetSID
        self.mem[0xFEA3] = 1

    def start(self, sid):
        m = self.mem
        if m[RES_HI + sid] == 0:
            return
        a = m[RES_HI + sid] << 8 | m[RES_LO + sid]
        if m[a + 4] == 7:                   # music ($65EA)
            r = self.addr[1]
            m[0xFEA3] = 1
            m[0xFEA1] = r >> 8
            m[0xFEA2] = r & 0xFF
            self.call(0x4C76)               # (relocation)
            self.call(r + 4, sid)
        else:                               # an effect ($664D)
            self.call(0x5093, sid)
            self.call(0x4D0A, sid)
            m[0xFE71] = 1                   # (the main loop's queue flag)

    def stop(self, sid):
        self.call(0x5093, sid)

    def stop_music(self):
        self.call(0x4CAA)

    def tick(self):                         # (the IRQ, $1836)
        m = self.mem
        x = m[0xFEA3]
        m[0xFEA1] = m[RES_HI + x]
        m[0xFEA2] = m[RES_LO + x]
        return self.call(0x481B)

    def playing(self, sid):
        m = self.mem
        if m[0x546D] == sid and m[0x4816]:
            return True
        return any(m[0x4772 + i] == sid or m[0x479C + i] == sid for i in range(4))


class ZakDriver(Driver):
    ENGINE = "AA"
    RES_HI, RES_LO, LOCK = 0x7441, 0x74C0, 0x753F
    CHAN_BUFFERS = {3: 0x4406, 4: 0x4433, 5: 0x4460}   # (the engine's init, AA $04F6)
    FIXED = {1: 0xC300}                                # the music code, built for it
    FREE = [(0xA100, 0xC300), (0xC740, 0xD000), (0xE000, 0xFB00)]

    def init(self):
        self.call(0x4081)

    def start(self, sid):
        m = self.mem
        if m[self.RES_HI + sid] == 0:
            return
        a = m[self.RES_HI + sid] << 8 | m[self.RES_LO + sid]
        if m[a + 4] == 7:                   # music ($57A5)
            self.call(0xC304, sid)
        else:                               # an effect ($57BC)
            m[0xFC31] |= 0x80
            self.call(0x3E52, sid)
            self.call(0x3FCE, sid)
            m[0xFC31] &= 0x7F
            m[0xFC32] = 1                   # (the main loop's queue flag, $1293)

    def stop(self, sid):
        self.call(0x3E52, sid)

    def stop_music(self):
        self.call(0x4332)

    def tick(self):                         # (the IRQ, $1345)
        return self.call(0x3FE0)

    def playing(self, sid):
        return bool(self.mem[self.LOCK + sid] & 0x7F)


def driver(game, first=(), engine_disk=None):
    """The reference driver for the game."""
    if game.game == "mm":
        return MMDriver(game, first)
    if not engine_disk:
        raise SystemExit("Zak's engine is on disk 1 side A: give it (--engine-disk)")
    eng = c64data.cbm_file(open(engine_disk, "rb").read(), "AA")
    return ZakDriver(game, first, eng)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("disk1")
    ap.add_argument("disk2")
    ap.add_argument("ids", type=int, nargs="+")
    ap.add_argument("--ticks", type=int, default=100)
    ap.add_argument("--engine-disk")
    a = ap.parse_args()
    g = c64data.C64Game(a.disk1, a.disk2)
    for sid in a.ids:
        d = driver(g, [sid], a.engine_disk)
        d.init()
        d.take()
        d.start(sid)
        print(sid, "start", d.take())
        for t in range(a.ticks):
            d.tick()
            print(" ", t, d.take())
            if not d.playing(sid):
                break


if __name__ == "__main__":
    main()
