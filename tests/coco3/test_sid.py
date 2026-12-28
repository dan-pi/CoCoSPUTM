#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""xSID: the C64 sound driver translated to the 6809 (sid6502.py) against
the original 6502 code, run in py65 (c64run.py).

Runs build/coco3/sidtest/SIDTEST.BIN's psid_* functions in the headless
harness on the game's own sounds and checks every call's SID writes are
the original's, in the same order, and that "playing" agrees. The C64 data
isn't in the repository: build the test program from the game's disks
(make -f Makefile.coco3 sidtest C64DISKS="DISK1.d64 DISK2.d64", for Zak
also C64BOOT=DISK1A.d64) and set SPUTM_C64_MM ("DISK1.d64:DISK2.d64") or
SPUTM_C64_ZAK ("DISK2A.d64:DISK2B.d64:DISK1A.d64") to the same disks.
"""

import os
import re
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
sys.path.insert(0, os.path.join(ROOT, "tools", "coco3"))
import coco3sim  # noqa: E402
import c64data  # noqa: E402

BUILD = os.path.join(ROOT, os.environ.get("SPUTM_BUILD", os.path.join("build", "coco3")), "sidtest")
BLOB_BLOCK = 0x2F
SENTINEL = 0x7FF0
STACK = 0x7E00
SID = 0xFF40
TICKS = int(os.environ.get("SPUTM_SID_TICKS", "400"))


def symbols():
    out = {}
    with open(os.path.join(BUILD, "SIDTEST.map")) as f:
        for line in f:
            m = re.search(r"Symbol: (\S+) .*= ([0-9A-F]{4})", line)
            if m:
                out[m.group(1)] = int(m.group(2), 16)
    return out


class Coco:
    def __init__(self, blob):
        self.m = coco3sim.Machine()
        self.m.sid_base = SID
        self.m.io[0x7F] = 0x33                 # the floppy's Multi-Pak slot picked
        self.sim = coco3sim.Sim(self.m)
        self.sim.boot_like_disk_basic()
        with open(os.path.join(BUILD, "SIDTEST.BIN"), "rb") as f:
            self.sim.loadm(f.read())
        self.m.init0 = 0x4C
        self.sym = symbols()
        self.m.ram[BLOB_BLOCK * 0x2000:BLOB_BLOCK * 0x2000 + len(blob)] = blob
        self.m.write_byte(self.sym["_psid_blob_block"], BLOB_BLOCK)

    def call(self, name, *args, limit=5_000_000):
        sp = STACK - 2 - 2 * len(args)
        m = self.m
        m.write_word(sp, SENTINEL)
        for i, a in enumerate(args):
            m.write_word(sp + 2 + 2 * i, a & 0xFFFF)
        self.sim.start(self.sym[name], sp)
        self.sim.cpu.set_cc(0x50)
        cpu = self.sim.cpu
        start = cpu.cycles
        while cpu.program_counter.value != SENTINEL:
            self.sim.step()
            if cpu.cycles - start > limit:
                raise RuntimeError(f"{name} did not return")
        self.cycles = cpu.cycles - start
        return cpu.accu_d.value

    def writes(self):
        out = [(r, v) for _t, r, v in self.m.sid_log]
        self.m.sid_log = []
        return out


class SidDriverTest(unittest.TestCase):
    def check_sound(self, g, blob, sid):
        try:
            import c64run
            ref = c64run.driver(g, [sid], self.engine_disk)
        except ImportError:
            self.skipTest("needs py65 (pip install py65)")
        ref.init()
        ref.take()
        coco = Coco(blob)
        coco.call("_psid_init")
        coco.writes()
        ref.start(sid)
        coco.call("_psid_start", sid)
        self.assertEqual(coco.writes(), ref.take(), f"sound {sid}: writes when started")
        worst = 0
        for t in range(TICKS):
            ref.tick()
            coco.call("_psid_tick")
            worst = max(worst, coco.cycles)
            self.assertEqual(coco.writes(), ref.take(), f"sound {sid}: tick {t}")
            self.assertEqual(coco.m.io[0x7F], 0x33, "the Multi-Pak's slot put back")
            self.assertEqual(coco.m.sid_off_slot, 0, "SID touched only with its slot picked")
            playing = ref.playing(sid)
            self.assertEqual(bool(coco.call("_psid_playing", sid) & 0xFF), playing,
                             f"sound {sid}: playing, tick {t}")
            if not playing:
                break
        return worst

    def test_sounds(self):
        with open(os.path.join(BUILD, "sid_drv.asm")) as f:
            title = f.readline()
        game = "ZAK" if "Zak" in title else "MM" if "Maniac" in title else None
        if game is None:
            self.skipTest("the test program was built without C64 disks")
        spec = os.environ.get(f"SPUTM_C64_{game}")
        if not spec:
            self.skipTest(f"built for {game}: set SPUTM_C64_{game}")
        disks = spec.split(":")
        g = c64data.C64Game(disks[0], disks[1])
        self.engine_disk = disks[2] if len(disks) > 2 else None
        sounds = [i for i in range(len(g.sounds)) if g.sound(i)]
        blob = c64data.blob(g)
        ids = os.environ.get("SPUTM_SID_IDS")
        # (0 is "no sound", 1-2 the music code, 3-5 the driver's channel buffers)
        ids = [int(x) for x in ids.split(",")] if ids else sorted(set(sounds) - {0, 1, 2, 3, 4, 5})
        worst = 0
        for sid in ids:
            with self.subTest(sound=sid):
                worst = max(worst, self.check_sound(g, blob, sid))
        print(f"  {game}: {len(ids)} sounds match, at most {worst} cycles a tick "
              f"({worst * 100 / 29830:.0f}% of a frame)")


if __name__ == "__main__":
    unittest.main()
