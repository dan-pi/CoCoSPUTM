#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""The PCjr player's SID output (pcjr_player.asm, v3 and v4 games) against
tools/coco3/pcjrsound.py: the frequency word of every divider, the probe,
the noise voice's choice and the levels, and the envelope's gating.

Build first: make -f Makefile.coco3 GAME=loom pcjrtest (any v3/v4 GAME, so
that SCUMM_V3 is set). Random chip states are always checked; with
SPUTM_DOS_INDY3 / SPUTM_DOS_LOOM (the game's directory) or
SPUTM_LEC_MONKEY (its .001 file) every PCjr sound there is played too. The
game files aren't in the repository.
"""

import os
import random
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "coco3"))

import pcjrsound  # noqa: E402
from test_pcjr import Coco, BLOCK  # noqa: E402

SID = 0xFF40
CSIZE, C_TIME, C_FREQ, C_VOL = 50, 0, 8, 10
NOISE, PULSE = 0x81, 0x41
RATES = (7331, 3666, 1833)
LEVELS = (15, 12, 9, 8, 6, 5, 4, 3, 2, 2, 2, 1, 1, 1, 1, 0)
TICKS = int(os.environ.get("SPUTM_PCJR_TICKS", "600"))


def tone_word(div):
    return min(0xFFFF, 1876715 // div) if div >= 29 else 0xFFFF


class Model:
    """What the SID's voices should be after a tick: from the chip's state."""

    def __init__(self):
        self.freq = [None] * 3
        self.wave = [None] * 3
        self.level = [0] * 3
        self.gated = [False] * 3

    def tick(self, chip):
        """chip: pcjrsound's [(divider, attenuation)] x3 + (mode, rate, att)."""
        att = [15 if not d else a for d, a in chip[:3]]
        _mode, rate, natt = chip[3]
        noise = None
        if natt < 15:
            free = [v for v in range(3) if att[v] == 15]
            v = free[-1] if free else max(range(3), key=lambda k: att[k])
            if free or att[v] >= natt:      # (not over a louder voice)
                noise = v
                att[v] = natt
        for v in range(3):
            if v == noise:
                self.wave[v] = NOISE
                self.freq[v] = RATES[rate] if rate < 3 else tone_word(chip[2][0]) >> 4
            else:
                self.wave[v] = PULSE
                self.freq[v] = tone_word(chip[v][0])
            self.level[v] = LEVELS[att[v]]
        return noise


class Harness:
    def __init__(self, resource=b"\0" * 32):
        self.c = Coco(resource, 0)
        m = self.c.m
        m.sid_base, m.sid_slot = SID, 0
        m.io[0x7F] = 0x33
        self.reg = [0] * 25
        self.gate_ons = 0
        m.write_byte(self.c.sym["_pj_dev"], 1)
        m.write_byte(self.c.sym["_gmc_slot"], 4)

    def check(self, test, model, where):
        """Replay the new register writes, then compare with the model."""
        m = self.c.m
        for _cycle, r, val in m.sid_log:
            if r in (4, 11, 18):
                if val & 1 and not self.reg[r] & 1:
                    self.gate_ons += 1
                    test.assertTrue(self.reg[r + 2] >> 4, f"{where}: a silent voice gated on")
            if r in (6, 13, 20) and self.reg[r - 2] & 1:
                test.assertLessEqual(val, self.reg[r], f"{where}: sustain raised while gated")
            self.reg[r] = val
        m.sid_log.clear()
        test.assertEqual(m.io[0x7F], 0x33, f"{where}: $FF7F not put back")
        test.assertEqual(m.sid_off_slot, 0, f"{where}: SID written in another slot")
        for v in range(3):
            base = 7 * v
            freq = self.reg[base] | self.reg[base + 1] << 8
            ctl, sr = self.reg[base + 4], self.reg[base + 6]
            test.assertEqual((freq, ctl & 0xFE, sr),
                             (model.freq[v], model.wave[v] & 0xFE, model.level[v] << 4),
                             f"{where}: voice {v} (frequency, waveform, sustain)")
            if model.level[v]:
                test.assertTrue(ctl & 1, f"{where}: voice {v} sounding but not gated")
            test.assertEqual(self.reg[base + 5], 0)
            test.assertEqual(self.reg[base + 3], 8)
        test.assertEqual(self.reg[24], 0x0F)


class SidTest(unittest.TestCase):
    def test_frequencies(self):
        h = Harness()
        c, m = h.c, h.c.m
        wave, key = c.sym["wave"], c.sym["key"]
        nrate = c.sym["nrate"]
        worst = 0
        for div in range(1024):
            for low in (0, 63):
                m.write_byte(wave, PULSE)
                m.write_word(key, div << 6 | low)
                got = c.call("sid_freq")
                worst = max(worst, c.cycles)
                self.assertEqual(got, tone_word(div), f"tone, divider {div}")
                m.write_byte(wave, NOISE)
                m.write_byte(nrate, 3)
                self.assertEqual(c.call("sid_freq"), tone_word(div) >> 4, f"noise 3, {div}")
        for rate in range(3):
            m.write_byte(nrate, rate)
            self.assertEqual(c.call("sid_freq"), RATES[rate])
        self.assertLess(worst, 2000)

    def test_probe(self):
        # sid_probe's Z, by how many of its reads differ
        for changes in (0, 3, 4, 16):
            h = Harness()
            m = h.c.m
            seen = [0, 0]       # (compares made, the value)
            read = m.read_byte

            def fake(addr, read=read, seen=seen, changes=changes):
                if addr != SID + 0x1B:
                    return read(addr)
                pc = h.c.sim.cpu.program_counter.value
                if read(pc - 3) == 0xB1:        # CMPA: the compare
                    seen[0] += 1
                    if seen[0] <= changes:
                        seen[1] += 1
                return seen[1]
            m.read_byte = fake
            h.c.sim.m = m
            h.c.call("sid_probe")
            z = bool(h.c.sim.cpu.get_cc_value() & 4)
            self.assertEqual(not z, changes >= 4, f"{changes} changes")
            self.assertEqual(m.io[0x7F], 0x33)

    def set_state(self, h, state):
        base = h.c.sym["chans"]
        for i, (time, freq, vol) in enumerate(state):
            at = base + i * CSIZE
            h.c.m.write_word(at + C_TIME, time)
            h.c.m.write_word(at + C_FREQ, freq)
            h.c.m.write_word(at + C_VOL, vol)

    @staticmethod
    def chip(state):
        out = []
        for i, (time, freq, vol) in enumerate(state):
            f = freq >> 6
            att = (65535 - vol) >> 12 if (vol and time) else 15
            out.append((f, att) if i < 3 else (1 if f & 4 else 0, f & 3, att))
        return out

    def test_random_states(self):
        rnd = random.Random(1)
        h, model = Harness(), Model()
        c = h.c
        c.m.write_word(c.sym["gshadow"] + 8, 0xFFFF)    # (not set up: gatt $FF)
        state = [[1, 20000, 0] for _ in range(4)]
        noisy = set()
        for t in range(3000):
            for i, ch in enumerate(state):
                if rnd.random() < 0.3:
                    ch[0] = rnd.choice((0, 1, 5))
                if rnd.random() < 0.3:
                    ch[2] = rnd.choice((0, rnd.randrange(65536), 65535, 40000))
                if rnd.random() < 0.3:
                    ch[1] = rnd.choice((rnd.randrange(64, 65536), 0, 63, 30000))
                    if i == 3:
                        ch[1] = rnd.randrange(64, 1024)
            self.set_state(h, state)
            c.call("out_sid")
            noisy.add(model.tick(self.chip(state)))
            h.check(self, model, f"state {t}")
        self.assertEqual(noisy, {None, 0, 1, 2})
        c.call("pcjr_silence")
        regs = {r: v for _c, r, v in c.m.sid_log}
        self.assertEqual([regs[r] for r in (4, 11, 18, 6, 13, 20)], [0] * 6)

    def play(self, sounds, name):
        total = gates = noise = 0
        for sid in sorted(sounds):
            ticks, ok, _loop = pcjrsound.play(sounds, sid)
            if not ok or not ticks or len(sounds[sid]) > 0x4000:  # (two blocks are mapped)
                continue
            h, model = Harness(sounds[sid]), Model()
            h.c.call("_pjt_begin", BLOCK, 0)
            for t, chip in enumerate(ticks[:TICKS]):
                h.c.call("_pjt_tick")
                if t + 1 == len(ticks):
                    break           # (the last: the player has let go)
                noise += model.tick(chip) is not None
                h.check(self, model, f"{name} sound {sid}: tick {t}")
                total += 1
            gates += h.gate_ons
        print(f"  {name}: {total} ticks match, {gates} gates, noise in {noise}")
        self.assertTrue(gates)

    def test_games(self):
        games = (("indy3", "SPUTM_DOS_INDY3", pcjrsound.load_sounds_v3),
                 ("loom", "SPUTM_DOS_LOOM", pcjrsound.load_sounds_v3),
                 ("monkey", "SPUTM_LEC_MONKEY", pcjrsound.load_sounds_v4))
        if not any(os.environ.get(e) for _n, e, _f in games):
            self.skipTest("set SPUTM_DOS_INDY3, SPUTM_DOS_LOOM or SPUTM_LEC_MONKEY")
        for name, env, load in games:
            if os.environ.get(env):
                with self.subTest(game=name):
                    sounds = load(os.environ[env])
                    if name == "monkey":
                        self.header(6)
                    self.play(sounds, name)
                    self.header(4)

    hdr = 4

    def header(self, n):
        SidTest.hdr = pcjrsound.HEADER = n


_init = Coco.__init__


def _coco(self, resource, offset):
    _init(self, resource, offset)
    self.m.write_byte(self.sym["_pj_hdr"], SidTest.hdr)


Coco.__init__ = _coco

if __name__ == "__main__":
    unittest.main()
