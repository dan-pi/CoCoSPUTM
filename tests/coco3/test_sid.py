#!/usr/bin/env python3
"""xSID: the CoCo's C64 sound driver (sid_player.c) against sidplayer.py.

Runs build/coco3/sidtest/SIDTEST.BIN's psid_* functions in the headless
harness on the C64 versions' own sounds and checks every tick's SID writes
match the Python port's. The C64 data isn't in the repository: set
SPUTM_C64_MM and/or SPUTM_C64_ZAK to the game's two .d64 sides
("DISK1.d64:DISK2.d64"); a game without one is skipped.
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
import sidplayer  # noqa: E402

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


def games():
    for game in ("MM", "ZAK"):
        spec = os.environ.get(f"SPUTM_C64_{game}")
        if spec:
            yield game, c64data.C64Game(*spec.split(":"))


class SidDriverTest(unittest.TestCase):
    def check_sound(self, g, sounds, blob, sid):
        ref = sidplayer.PlayerSID(sounds)
        ref.log = []
        coco = Coco(blob)
        coco.call("_psid_init")
        coco.writes()
        ref.startSound(sid)
        coco.call("_psid_start", sid)
        self.assertEqual(coco.writes(), ref.log, f"sound {sid}: writes when started")
        ref.log = []
        worst = 0
        for t in range(TICKS):
            want = ref.tick()
            if ref.overrun:
                return worst                   # (the data runs off its end: undefined)
            coco.call("_psid_tick")
            worst = max(worst, coco.cycles)
            self.assertEqual(coco.writes(), want, f"sound {sid}: tick {t}")
            self.assertEqual(coco.m.io[0x7F], 0x33, "the Multi-Pak's slot put back")
            self.assertEqual(coco.m.sid_off_slot, 0, "SID touched only with its slot picked")
            if not ref.getSoundStatus(sid):
                break
        return worst

    def test_sounds(self):
        found = False
        for name, g in games():
            found = True
            sounds = {i: g.sound(i) for i in range(len(g.sounds)) if g.sound(i)}
            blob = c64data.blob(g)
            ids = os.environ.get("SPUTM_SID_IDS")
            # (0 is "no sound", and 3-5 name the driver's own channel buffers)
            ids = [int(x) for x in ids.split(",")] if ids else sorted(set(sounds) - {0, 3, 4, 5})
            worst = 0
            for sid in ids:
                with self.subTest(game=name, sound=sid):
                    worst = max(worst, self.check_sound(g, sounds, blob, sid))
            print(f"  {name}: {len(ids)} sounds match, at most {worst} cycles a tick "
                  f"({worst * 100 / 29830:.0f}% of a frame)")
        if not found:
            self.skipTest("set SPUTM_C64_MM or SPUTM_C64_ZAK")


if __name__ == "__main__":
    unittest.main()
