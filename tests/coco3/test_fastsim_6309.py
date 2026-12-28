#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Unit tests for HD6309 native mode in fastsim.c."""

import ctypes as ct
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..",
                                "tools", "coco3"))
import coco3sim  # noqa: E402
import fastsim  # noqa: E402

CODE = 0x4000
BASE = 0x38 * 0x2000


class Fastsim6309Tests(unittest.TestCase):
    def setUp(self):
        self.core = fastsim.load_core()
        self.m = self.core.fs_machine().contents
        slow = coco3sim.Machine()
        sim = coco3sim.Sim(slow)
        fastsim.set_cycles(self.core, sim.cpu.opcode_dict)
        ct.memset(ct.byref(self.m), 0, ct.sizeof(self.m))
        self.m.mmu[:] = slow.mmu
        self.m.io[:] = list(slow.io)
        self.m.an[:] = [32] * 4
        self.m.s = 0x2000
        self.core.fs_cpu6309(1)

    def load(self, addr, data):
        for i, b in enumerate(data):
            self.m.ram[BASE + addr + i] = b

    def step(self, n=1):
        for _ in range(n):
            self.core.fs_step()
            self.assertEqual(self.m.bad, 0, f"bad={self.m.bad:#x} at pc=${self.m.pc:04X}")

    def test_probe_clrd_6809_vs_6309(self):
        # platform.c probe: $10 $4F is CLRD on 6309 (clears A and B), CLRA on 6809
        self.core.fs_cpu6309(0)
        self.m.a, self.m.b, self.m.pc = 0x12, 0x34, CODE
        self.load(CODE, [0x10, 0x4F])
        self.step()
        self.assertEqual((self.m.a, self.m.b), (0x00, 0x34))

        self.core.fs_cpu6309(1)
        self.m.a, self.m.b, self.m.pc = 0x12, 0x34, CODE
        self.step()
        self.assertEqual((self.m.a, self.m.b), (0x00, 0x00))
        self.assertEqual(self.m.cc & 0x0F, 0x04)  # Z=1, N=V=C=0

    def test_ldmd_and_native_irq_rti(self):
        self.m.pc = CODE
        self.load(CODE, [0x11, 0x3D, 0x01])  # LDMD #1
        self.step()
        self.assertEqual(self.m.md, 1)

        # Simulate native-mode IRQ stacking + RTI
        self.m.init0 = 0x20  # IRQ enabled
        self.m.irqm = 0x08   # vsync IRQ enabled
        self.m.irqp = 0x08
        self.m.cc = 0x00     # I=0
        self.m.pc = CODE
        self.m.a, self.m.b, self.m.w = 0x11, 0x22, 0x3344
        self.m.x, self.m.y, self.m.u, self.m.dp = 0x5566, 0x7788, 0x99AA, 0x12
        self.m.next_vsync = 100
        self.m.cyc = 0
        # Put NOP at CODE, RTI at $5000, vector $FFF8 -> $5000
        self.load(CODE, [0x12])  # NOP
        self.load(0x5000, [0x3B])  # RTI
        self.m.ram[0x7E000 + 0x1FF8] = 0x50
        self.m.ram[0x7E000 + 0x1FF9] = 0x00
        self.m.init0 |= 0x08  # $FE00-$FFFF constant page enabled
        self.m.s = 0x2000

        why = self.core.fs_run(0)
        self.assertEqual(why, 1)
        # Native IRQ pushes 14 bytes (including E and F)
        self.assertEqual(self.m.s, 0x2000 - 14)
        self.assertEqual(self.m.ram[BASE + 0x2000 - 10], 0x44)  # F
        self.assertEqual(self.m.ram[BASE + 0x2000 - 11], 0x33)  # E

        # Clobber registers, then execute RTI at $5000
        self.m.pc = 0x5000
        self.m.a = self.m.b = 0
        self.m.w = 0
        self.step()
        self.assertEqual(self.m.s, 0x2000)
        self.assertEqual((self.m.a, self.m.b, self.m.w), (0x11, 0x22, 0x3344))
        self.assertEqual((self.m.x, self.m.y, self.m.u, self.m.dp), (0x5566, 0x7788, 0x99AA, 0x12))
        self.assertEqual(self.m.pc, CODE + 1)

    def test_tfm_all_modes(self):
        # TFM X+,U+ ($11 $38 $13)
        self.load(0x3000, [0x10, 0x20, 0x30, 0x40])
        self.m.x, self.m.u, self.m.w, self.m.pc = 0x3000, 0x3100, 4, CODE
        self.load(CODE, [0x11, 0x38, 0x13])
        self.step()
        self.assertEqual(list(self.m.ram[BASE + 0x3100:BASE + 0x3104]), [0x10, 0x20, 0x30, 0x40])
        self.assertEqual((self.m.x, self.m.u, self.m.w), (0x3004, 0x3104, 0))

        # TFM Y,X+ ($11 $3B $21) - block fill
        self.m.ram[BASE + 0x3200] = 0xAA
        self.m.y, self.m.x, self.m.w, self.m.pc = 0x3200, 0x3300, 5, CODE
        self.load(CODE, [0x11, 0x3B, 0x21])
        self.step()
        self.assertEqual(list(self.m.ram[BASE + 0x3300:BASE + 0x3305]), [0xAA] * 5)
        self.assertEqual((self.m.y, self.m.x, self.m.w), (0x3200, 0x3305, 0))

    def test_ldq_stq_and_w_ops(self):
        # LDQ #imm32 ($CD), STQ ext ($10 $FD), LDW #imm ($10 $86), ADDW #imm ($10 $8B)
        self.m.pc = CODE
        self.load(CODE, [
            0xCD, 0x12, 0x34, 0x56, 0x78,  # LDQ #$12345678
            0x10, 0xFD, 0x35, 0x00,        # STQ $3500
            0x10, 0x86, 0x00, 0x10,        # LDW #$0010
            0x10, 0x8B, 0x00, 0x25,        # ADDW #$0025
        ])
        self.step(4)
        self.assertEqual((self.m.a, self.m.b), (0x12, 0x34))
        self.assertEqual(list(self.m.ram[BASE + 0x3500:BASE + 0x3504]), [0x12, 0x34, 0x56, 0x78])
        self.assertEqual(self.m.w, 0x0035)

    def test_tfr_addr_and_oim_aim_sexw(self):
        self.m.pc = CODE
        self.m.a, self.m.b, self.m.w = 0x10, 0x20, 0x8001
        self.load(CODE, [
            0x14,              # SEXW -> D = $FFFF
            0x1F, 0x9F,        # TFR B,F -> F = $FF
            0x10, 0x30, 0x06,  # ADDR D,W -> W = $80FF + $FFFF = $80FE
        ])
        self.step(3)
        self.assertEqual((self.m.a, self.m.b), (0xFF, 0xFF))
        self.assertEqual(self.m.w, 0x80FE)

        # OIM #$0F, $3600 (ext: $71 $0F $36 $00), AIM #$F5, $3600 ($72 $F5 $36 $00)
        self.m.ram[BASE + 0x3600] = 0xA0
        self.m.pc = CODE
        self.load(CODE, [
            0x71, 0x0F, 0x36, 0x00,
            0x72, 0xF5, 0x36, 0x00,
        ])
        self.step(2)
        self.assertEqual(self.m.ram[BASE + 0x3600], 0xA5)

    def test_indexed_w_and_ef_offsets(self):
        self.m.w = 0x3700
        self.m.ram[BASE + 0x3700] = 0x42
        self.m.ram[BASE + 0x3702] = 0x99
        self.m.pc = CODE
        self.load(CODE, [
            0xA6, 0xCF,        # LDA ,W++
            0xE6, 0x8F,        # LDB ,W
        ])
        self.step(2)
        self.assertEqual((self.m.a, self.m.b, self.m.w), (0x42, 0x99, 0x3702))


if __name__ == "__main__":
    unittest.main()
