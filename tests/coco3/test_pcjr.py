#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""The PCjr music player on the 6809 (pcjr_player.asm) against the Python
one (tools/coco3/pcjrsound.py: ScummVM's Player_V2 in PCjr mode, and the
same SN76489 -> AY mapping).

Runs build/coco3/pcjrtest/PCJRTEST.BIN in the headless harness: each
sound's DOS resource in memory, then tick after tick, checking the AY
register writes are the reference's (the registers that changed, in
order). The DOS files aren't in the repository: set SPUTM_DOS_MM to the
DOS Maniac Mansion's directory (00.LFL ...). make -f Makefile.coco3
pcjrtest builds the program.
"""

import os
import re
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
sys.path.insert(0, os.path.join(ROOT, "tools", "coco3"))

import coco3sim  # noqa: E402
import pcjrsound  # noqa: E402

BUILD = os.path.join(ROOT, os.environ.get("SPUTM_BUILD", os.path.join("build", "coco3")), "pcjrtest")
BLOCK = 0x30
SENTINEL = 0x7FF0
STACK = 0x7E00
TICKS = int(os.environ.get("SPUTM_PCJR_TICKS", "600"))


def symbols():
    out = {}
    with open(os.path.join(BUILD, "PCJRTEST.map")) as f:
        for line in f:
            m = re.search(r"Symbol: (\S+) .*= ([0-9A-F]{4})", line)
            if m:
                out[m.group(1)] = int(m.group(2), 16)
    return out


class Coco:
    def __init__(self, resource, offset):
        self.m = coco3sim.Machine()
        self.sim = coco3sim.Sim(self.m)
        self.sim.boot_like_disk_basic()
        with open(os.path.join(BUILD, "PCJRTEST.BIN"), "rb") as f:
            self.sim.loadm(f.read())
        self.m.init0 = 0x4C
        self.sym = symbols()
        at = BLOCK * 0x2000 + offset
        self.m.ram[at:at + len(resource)] = resource

    def call(self, name, *args, limit=2_000_000):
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
        n = self.m.read_byte(self.sym["_pjt_n"]) << 8 | self.m.read_byte(self.sym["_pjt_n"] + 1)
        base = self.sym["_pjt_log"]
        out = [(self.m.read_byte(base + 2 * k), self.m.read_byte(base + 2 * k + 1)) for k in range(n)]
        self.m.write_word(self.sym["_pjt_n"], 0)
        return out


def expected(regs):
    """The AY writes per tick: registers 0-10 that changed (all at first)."""
    shadow = [None] * 11
    out = []
    for r in regs:
        w = []
        for k in range(11):
            if r[k] != shadow[k]:
                w.append((k, r[k]))
                shadow[k] = r[k]
        out.append(w)
    return out


class PcjrPlayerTest(unittest.TestCase):
    def gmc(self, sounds, ids):
        """Playing on the GMC leaves the player's four channels as playing on
        the AY does, tick by tick (its output touches nothing of theirs)."""
        for sid in ids:
            cocos = []
            for dev in (0, 1):
                coco = Coco(sounds[sid], 0)
                coco.m.gmc_slot = 1
                coco.m.write_byte(coco.sym["_pj_dev"], dev)
                coco.m.write_byte(coco.sym["_gmc_slot"], 1)
                coco.call("_pjt_begin", BLOCK, 0)
                cocos.append(coco)
            base = cocos[0].sym["chans"]
            for t in range(TICKS):
                state, on = [], 0
                for coco in cocos:
                    on = coco.call("_pjt_tick") & 0xFF
                    coco.writes()
                    state.append(bytes(coco.m.read_byte(base + k) for k in range(4 * 50)))
                self.assertEqual(state[0], state[1], f"sound {sid} on the GMC: tick {t}")
                if not on:
                    break
            self.assertTrue(cocos[1].m.gmc_log)

    def test_sounds(self):
        dosdir = os.environ.get("SPUTM_DOS_MM")
        if not dosdir:
            self.skipTest("set SPUTM_DOS_MM")
        sounds = pcjrsound.load_sounds(dosdir)
        ids = os.environ.get("SPUTM_PCJR_IDS")
        ids = [int(x) for x in ids.split(",")] if ids else [50, 58]   # (the music)
        worst = 0
        for sid in ids:
            with self.subTest(sound=sid):
                ticks, ok, _loop = pcjrsound.play(sounds, sid)
                self.assertTrue(ok)
                want = expected(pcjrsound.ay_ticks(ticks))
                for offset in (0, 0x1F00):          # (and across a block end)
                    coco = Coco(sounds[sid], offset)
                    coco.call("_pjt_begin", BLOCK, offset)
                    coco.writes()
                    for t, w in enumerate(want[:TICKS]):
                        on = coco.call("_pjt_tick") & 0xFF
                        worst = max(worst, coco.cycles)
                        self.assertEqual(coco.writes(), w, f"sound {sid} (at {offset:#x}): tick {t}")
                        if t + 1 < len(ticks):
                            self.assertTrue(on, f"sound {sid}: over early, tick {t}")
        self.gmc(sounds, ids)
        print(f"  {len(ids)} sounds match, at most {worst} cycles a tick "
              f"({worst * 100 / 29830:.0f}% of a frame)")


if __name__ == "__main__":
    unittest.main()
