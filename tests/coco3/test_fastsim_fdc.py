#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Unit tests for fastsim.py FDC timing and read-error injection."""

import ctypes as ct
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..",
                                "tools", "coco3"))
import coco3sim  # noqa: E402
import fastsim  # noqa: E402


class FakeEngine(fastsim.FastEngine):
    """Lightweight FastEngine subclass without needing a built game disk."""
    def __init__(self, **kw):
        self.core = fastsim.load_core()
        self.m = self.core.fs_machine().contents
        ct.memset(ct.byref(self.m), 0, ct.sizeof(self.m))
        self.m.next_vsync = coco3sim.CYCLES_PER_FRAME
        self.m.mmu[:] = [0x38 + i for i in range(8)]
        self.m.s = 0x2000
        self.disks = [bytes(80 * 2 * 18 * 256)]
        self.current = 0
        self.reads = 0
        self.pal = kw.get("pal", False)
        self.fdc_timing = kw.get("fdc_timing", False)
        self.fdc_step_ms = kw.get("fdc_step_ms", 6)
        self.fdc_fail_once = kw.get("fdc_fail_once", False)
        self.fdc_track = 0
        self.fdc_ms = 0.0

    def _set_args(self, track, side, sector, count, block, offset):
        # FastEngine.argument(n) reads 16-bit big-endian at m.s + 2 + 2*n
        for n, val in enumerate((track, side, sector, count, block, offset)):
            a = self.phys(self.m.s + 2 + 2 * n)
            self.m.ram[a] = (val >> 8) & 0xFF
            self.m.ram[a + 1] = val & 0xFF


class FastsimFdcTests(unittest.TestCase):
    def test_fdc_timing_advances_cycles_and_frames(self):
        e = FakeEngine(fdc_timing=True, fdc_step_ms=6)
        e.m.mmu[0] = 0x38
        e._set_args(track=20, side=0, sector=1, count=9, block=0x10, offset=0)
        e._read_run()
        # 20*6 + 15 (seek) + 100 (rot) + 100 (9 sectors) = 335 ms -> ~20 frames
        self.assertGreater(e.fdc_ms, 300.0)
        self.assertGreater(e.m.frame, 15)
        self.assertEqual(e.fdc_track, 20)
        self.assertEqual(e.reads, 9)

    def test_fdc_fail_once_falls_back_to_30ms(self):
        e = FakeEngine(fdc_timing=True, fdc_step_ms=6, fdc_fail_once=True)
        e.m.mmu[0] = 0x38
        e._set_args(track=10, side=0, sector=1, count=4, block=0x10, offset=0)
        e._read_run()
        # Returns WD1773 error 0x10 in D (A=0, B=0x10), falls back to 30ms & resets track to 0
        self.assertEqual((e.m.a, e.m.b), (0, 0x10))
        self.assertEqual(e.fdc_step_ms, 30)
        self.assertEqual(e.fdc_track, 0)
        self.assertEqual(e.reads, 0)

        # Next read succeeds using 30 ms step rate
        e._set_args(track=10, side=0, sector=1, count=4, block=0x10, offset=0)
        e._read_run()
        self.assertEqual((e.m.a, e.m.b), (0, 0))
        self.assertEqual(e.reads, 4)
        self.assertEqual(e.fdc_track, 10)


if __name__ == "__main__":
    unittest.main()
