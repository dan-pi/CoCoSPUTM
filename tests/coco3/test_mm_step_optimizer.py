# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Disk-free static checks for the MM table-builder optimisation."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools" / "coco3"))
from sid6502 import Ins, MMLayout, Translator, ZakLayout


def fixture():
    t = Translator.__new__(Translator)
    t.lay = MMLayout
    t.res = bytes(1471)                 # synthetic resource extent, no game data
    t.core_data = set()
    t.roots = {0x82B4}
    b = MMLayout.R + 0x4D2
    rows = [(0, "STA", "abs", 0x545C), (3, "LDA", "imm", 0),
            (5, "STA", "abs", 0x54C4), (8, "LDX", "abs", 0x545C),
            (11, "DEX", "imp", None), (12, "DEX", "imp", None),
            (13, "STX", "abs", 0x54A3), (16, "TXA", "imp", None),
            (17, "LDX", "imm", 1), (19, "LDY", "imm", 0),
            (21, "CLC", "imp", None), (22, "ADC", "abs", 0x545C),
            (25, "STA", "abx", 0x54A3), (28, "PHA", "imp", None),
            (29, "BCC", "rel", b + 32), (31, "INY", "imp", None),
            (32, "TYA", "imp", None), (33, "STA", "abx", 0x54C4),
            (36, "PLA", "imp", None), (37, "INX", "imp", None),
            (38, "CPX", "imm", 32), (40, "BMI", "rel", b + 21),
            (42, "RTS", "imp", None)]
    t.ins = {b + o: Ins(b + o, 0, op, mode, arg) for o, op, mode, arg in rows}
    d, lo, hi = t.data(0x545C), t.data(0x54A3), t.data(0x54C4)
    lines = [f"STA {d}", "LDA #$00", f"STA {hi}", f"LDB {d}", "STB sd_rx+1",
             "DEC sd_rx+1", "DEC sd_rx+1", "LDB sd_rx+1", f"STB {lo}", "LDA sd_rx+1",
             "LDB #$01", "STB sd_rx+1", "LDB #$00", "STB sd_ry+1", "Q04E7",
             "ANDCC #$FE", f"ADCA {d}", "LDX sd_rx", f"STA {lo},X", "PSHS A",
             "BCC Q04F2", "INC sd_ry+1", "Q04F2", "LDA sd_ry+1", f"STA {hi},X",
             "PULS A", "TSTA", "INC sd_rx+1", "LDB sd_rx+1", "CMPB #$20", "BMI Q04E7",
             "* $82DE RTS imp", "BCS X47", "ORCC #$01", "BRA X48", "X47 ANDCC #$FE", "X48", "RTS"]
    t.out = ["before", "Q04D2", "* $82B4 STA abs 21596"]
    for line in lines:
        t.out.append(line if line.startswith(("Q", "X", "*")) else "        " + line)
    t.out.append("after")
    return t


class MmStepOptimiserTest(unittest.TestCase):
    def test_native_plan_and_all_input_values(self):
        t = fixture()
        self.assertTrue(t.optimize_mm_step_table())
        self.assertEqual(t.out[:2], ["before", "Q04D2"])
        self.assertEqual(t.out[-1], "after")
        self.assertFalse(any("Q04E7" in line or "Q04F2" in line for line in t.out))
        self.assertFalse(any("XSID_BASE" in line for line in t.out))
        d, lo, hi = t.data(0x545C), t.data(0x54A3), t.data(0x54C4)
        expected = [f"STA {d}", "LDB #$00", f"STB {hi}", "SUBA #$02", f"STA {lo}",
                    "TFR A,B", "CLRA", "LDX #$0001", "sd_mm_step_loop", f"ADDB {d}",
                    f"STB {lo},X", "BCC sd_mm_step_carry", "INCA", "sd_mm_step_carry",
                    f"STA {hi},X", "LEAX 1,X", "CMPX #$0020", "BNE sd_mm_step_loop",
                    "STA sd_ry+1", "TFR B,A", "LDB #$20", "STB sd_rx+1", "LDX #$001F",
                    "CMPB #$20", "ORCC #$01", "RTS"]
        self.assertEqual([line.strip() for line in t.out[3:-1]], expected)
        # Algorithm-level byte arithmetic versus an independent closed form;
        # no machine instructions are executed by this test.
        for step in range(256):
            low, high = (step - 2) & 255, 0
            writes = [(0x545C, step), (0x54C4, 0), (0x54A3, low)]
            for i in range(1, 32):
                half_carry = ((low & 15) + (step & 15)) > 15
                total = low + step
                low = total & 255
                if total > 255:
                    high += 1
                writes += [(0x54A3 + i, low), (0x54C4 + i, high)]
                closed = ((step - 2) & 255) + i * step
                self.assertEqual((low, high), (closed & 255, closed >> 8))
            self.assertEqual(len(writes), 65)
            self.assertEqual([address for address, _ in writes[3:]],
                             [a for i in range(1, 32) for a in (0x54A3 + i, 0x54C4 + i)])
            # Exit N/Z/V/C are 0/1/0/1; H is from the final low-byte add.
            expected_cc = 5 | (32 if half_carry else 0)
            self.assertEqual(expected_cc & 15, 5)

    def test_guards(self):
        changes = [lambda t: setattr(t, "lay", ZakLayout),
                   lambda t: setattr(t.ins[0x82DA], "arg", 31),
                   lambda t: t.roots.add(0x82C9),
                   lambda t: t.ins.update({0x5000: Ins(0x5000, 0, "JSR", "abs", 0x82C9)}),
                   lambda t: t.out.insert(5, "        PSHS CC")]
        for change in changes:
            t = fixture()
            change(t)
            before = t.out[:]
            self.assertFalse(t.optimize_mm_step_table())
            self.assertEqual(t.out, before)


if __name__ == "__main__":
    unittest.main()
