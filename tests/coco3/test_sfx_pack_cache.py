#!/usr/bin/env python3
# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Unit tests for Monkey Island's packed AdLib SFX RAM cache (sfx_ovl.c)."""
import os
import struct
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
DRV_SFX = os.path.join(ROOT, "build", "monkey", "m5", "eng-monkey", "DRV_SFX.BIN")
sys.path.insert(0, HERE)
import sim6809  # noqa: E402


def dummy_effect(prio, freq=0x20):
    """Minimal valid v4 AD effect payload (28 bytes): priority, ch 0, 1 instr, 2 notes."""
    return bytes([prio, 0,
                  1, freq, 0x01, 0x00, 0x10, 0x00, 0xF0, 0x00, 0xF0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                  2, 0x80, 0x10, 0x10, 0x10, 0x10, 0x00, 0x10, 0x10, 0x10, 0x10])


def padded_effect(prio, size):
    """Valid v4 AD effect padded with harmless 0x80 wait bytes to `size` bytes."""
    base = dummy_effect(prio, freq=(prio & 0x3F) + 0x10)
    assert size >= len(base)
    return base + b"\x80" * (size - len(base))


@unittest.skipUnless(os.path.exists(DRV_SFX), "requires built Monkey Island DRV_SFX.BIN")
class SfxPackCacheTest(unittest.TestCase):
    def _boot(self, arg):
        cpu = sim6809.CPU()
        with open(DRV_SFX, "rb") as f:
            code = f.read()
        self.assertLessEqual(len(code), 0x1800)
        # $8000-$9FFF is in cpu.m (DRV_SFX.BIN, V4_VARS at $9800-$9C40, hi-pool at $9C40-$9FFF);
        # $FFA5 maps $2B at $A000-$BFFF via cpu.blk(0x2B).
        cpu.m[0x8000:0x8000 + len(code)] = code
        cpu.m[0x9800:0x9C40] = bytes([0xA5]) * 0x0440
        cpu.wr(0xFFA5, 0x2B)
        b2b = cpu.blk(0x2B)
        b2b[:] = bytes([0x5A]) * 0x2000

        writes = []
        addr = [0]
        orig_wr = cpu.wr

        def port(a, v):
            if a == 0xFF50:
                addr[0] = v
            elif a == 0xFF51:
                writes.append((addr[0], v))
            else:
                orig_wr(a, v)

        cpu.wr = port
        self._call(cpu, 0, arg, 0x7000)
        return cpu, writes

    @staticmethod
    def _call(cpu, op, arg, p=0):
        cpu.s = 0x7F00
        for v in (p, arg, op):
            cpu.s -= 2
            cpu.wr16(cpu.s, v)
        cpu.call(0x8000)
        return cpu.b

    def _start_block(self, cpu, sid, payload):
        block = struct.pack("<I2s", len(payload) + 6, b"AD") + payload
        cpu.blk(0x30)[0x1E00:0x1E00 + len(block)] = block
        return self._call(cpu, 1, sid, 0x30)

    def test_hi_and_ext_pools_preserve_v4_vars_and_wrap(self):
        cpu, writes = self._boot(arg=0)  # OPL2, ext_ok=1
        self.assertEqual(self._call(cpu, 1, 10, 0), 0)  # miss before caching

        # 10 x 90-byte effects -> 920 B in $9C40 hi-pool, then spill into $2B:$1480 ext-pool.
        for sid in range(1, 22):
            self.assertEqual(self._start_block(cpu, sid, padded_effect(sid, 90)), 1)
            self._call(cpu, 2, 0xFF)  # stop all

        # V4_VARS ($9800-$9C40) and music driver area ($0000-$1480 in $2B) untouched.
        self.assertEqual(bytes(cpu.m[0x9800:0x9C40]), bytes([0xA5]) * 0x0440)
        self.assertEqual(bytes(cpu.blk(0x2B)[:0x1480]), bytes([0x5A]) * 0x1480)

        # Cache hits from both $9C40 hi-pool (sid 1) and $2B ext-pool (sid 15) without block arg.
        for sid in (1, 15):
            writes.clear()
            self.assertEqual(self._call(cpu, 1, sid, 0), 1)
            self._call(cpu, 4, 0)  # OP_TICK -> parses instrument/note and writes OPL regs
            self.assertTrue(any(r != 1 for r, _ in writes))
            self._call(cpu, 2, 0xFF)

        # Push past $2B ext-pool capacity (2432 B) to force wraparound cleanly.
        for sid in range(30, 55):
            self.assertEqual(self._start_block(cpu, sid, padded_effect(sid, 120)), 1)
            self._call(cpu, 2, 0xFF)
        self.assertEqual(bytes(cpu.m[0x9800:0x9C40]), bytes([0xA5]) * 0x0440)
        # Hi-pool entry (sid 1) is still cached even after ext-pool wrapped.
        self.assertEqual(self._call(cpu, 1, 1, 0), 1)

    def test_midi_disables_ext_pool_and_wraps_hi_pool(self):
        cpu, _ = self._boot(arg=2)  # ext_ok=0 (MIDI active)
        for sid in range(1, 16):
            self.assertEqual(self._start_block(cpu, sid, padded_effect(sid, 100)), 1)
            self._call(cpu, 2, 0xFF)
        # $2B untouched (all 0x5A), V4_VARS untouched (all 0xA5), latest hi-pool entry hits.
        self.assertEqual(bytes(cpu.blk(0x2B)), bytes([0x5A]) * 0x2000)
        self.assertEqual(bytes(cpu.m[0x9800:0x9C40]), bytes([0xA5]) * 0x0440)
        self.assertEqual(self._call(cpu, 1, 15, 0), 1)


if __name__ == "__main__":
    unittest.main()
