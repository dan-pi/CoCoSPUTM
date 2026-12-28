#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Tests for tools/coco3/audiowav.py and fastsim GMC/SSC audio logging."""

import ctypes as ct
import os
import struct
import sys
import tempfile
import unittest
import wave

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..",
                                "tools", "coco3"))
import audiowav  # noqa: E402
import coco3sim  # noqa: E402
import fastsim  # noqa: E402


def _read_wav(path):
    with wave.open(path, "rb") as wf:
        frames = wf.readframes(wf.getnframes())
        return wf.getframerate(), struct.unpack(f"<{wf.getnframes()}h", frames)


class AudioWavTests(unittest.TestCase):
    def test_gmc_sn76489_wav(self):
        # Latch ch0 period = 0x0FE (440 Hz approx), volume = 0 (max), then mute at frame 10
        events = [
            (0, 0x80 | 0x0E),   # ch0 tone low = 0xE
            (0, 0x0F),          # ch0 tone high = 0x0F -> 0x0FE
            (0, 0x90),          # ch0 vol = 0 (max)
            (10, 0x9F),         # ch0 vol = 15 (off)
            (15, 0x9F),
        ]
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "gmc.wav")
            audiowav.render_gmc(events, p)
            rate, pcm = _read_wav(p)
        self.assertEqual(rate, 22050)
        self.assertGreater(max(abs(s) for s in pcm[:3000]), 1000)
        self.assertEqual(max(abs(s) for s in pcm[4500:]), 0)

    def test_ssc_ay8913_wav(self):
        # AY chA period = 254, mixer enable tone A, vol A = 12, then mute at frame 10
        events = [
            (0, 0), (0, 254),   # R0 = 254
            (0, 1), (0, 0),     # R1 = 0
            (0, 7), (0, 0x3E),  # R7 = tone A enabled
            (0, 8), (0, 12),    # R8 = 12
            (10, 8), (10, 0),   # R8 = 0 (mute)
            (15, 8), (15, 0),
        ]
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "ssc.wav")
            audiowav.render_ssc(events, p)
            _, pcm = _read_wav(p)
        self.assertGreater(max(abs(s) for s in pcm[:3000]), 1000)
        self.assertEqual(max(abs(s) for s in pcm[4500:]), 0)

    def test_ym2413_wav(self):
        events = [
            (0, 0x30, 0x30),    # ch0 inst=3 (Piano), vol=0
            (0, 0x10, 0xAC),    # ch0 fnum low
            (0, 0x20, 0x18),    # ch0 key-on, block 4
            (12, 0x20, 0x08),   # key-off
        ]
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "opll.wav")
            audiowav.render_ym2413(events, p)
            _, pcm = _read_wav(p)
        self.assertGreater(max(abs(s) for s in pcm[:3000]), 500)

    def test_opl2_wav(self):
        events = [
            (0, 0x20, 0x01), (0, 0x23, 0x01),  # mul=1
            (0, 0x40, 0x10), (0, 0x43, 0x00),  # TL
            (0, 0xA0, 0x98),                   # fnum low
            (0, 0xB0, 0x31),                   # key-on, block 4
            (12, 0xB0, 0x11),                  # key-off
        ]
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "opl2.wav")
            audiowav.render_opl2(events, p)
            _, pcm = _read_wav(p)
        self.assertGreater(max(abs(s) for s in pcm[:3000]), 500)

    def test_fastsim_logs_gmc_and_ssc(self):
        core = fastsim.load_core()
        m = core.fs_machine().contents
        slow = coco3sim.Machine()
        sim = coco3sim.Sim(slow)
        fastsim.set_cycles(core, sim.cpu.opcode_dict)
        ct.memset(ct.byref(m), 0, ct.sizeof(m))
        m.mmu[:] = slow.mmu
        m.io[:] = list(slow.io)
        core.fs_gmc(1)
        # Write $90 to $FF41 (GMC) and $07 to $FF7E (SSC) in 6809 code
        base = 0x38 * 0x2000
        code = [
            0x86, 0x90, 0xB7, 0xFF, 0x41,  # LDA #$90; STA $FF41
            0x86, 0x07, 0xB7, 0xFF, 0x7E,  # LDA #$07; STA $FF7E
        ]
        for i, b in enumerate(code):
            m.ram[base + 0x4000 + i] = b
        m.pc = 0x4000
        core.fs_step()
        core.fs_step()
        core.fs_step()
        core.fs_step()
        self.assertEqual(core.fs_gmc_count(), 1)
        gmc_log = core.fs_gmc_log().contents
        self.assertEqual(gmc_log[0][1], 0x90)
        self.assertGreaterEqual(core.fs_ssc_count(), 1)


if __name__ == "__main__":
    unittest.main()
