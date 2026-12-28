# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Static Zak SID-copy optimisation checks: no disks, py65 or CPU execution.

Run: python3 -m unittest discover -s tests/coco3 -p test_sid_optimizer.py
"""
import random
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools" / "coco3"))
from sid6502 import Ins, MMLayout, Translator, ZakLayout


def fixture():
    t = Translator.__new__(Translator)
    t.lay = ZakLayout
    t.core_data = set()
    t.roots = {0x3FE0}
    rows = [
        (0x3FEC, "LDX", "imm", 6), (0x3FEE, "LDA", "abx", 0x4353),
        (0x3FF1, "TAY", "imp", None), (0x3FF2, "LDA", "abx", 0x439F),
        (0x3FF5, "STA", "aby", 0xD400), (0x3FF8, "LDA", "abx", 0x43A6),
        (0x3FFB, "STA", "aby", 0xD401), (0x3FFE, "CPX", "imm", 3),
        (0x4000, "BPL", "rel", 0x4014), (0x4002, "LDA", "abx", 0x438A),
        (0x4005, "STA", "aby", 0xD404), (0x4008, "LDA", "abx", 0x4368),
        (0x400B, "STA", "aby", 0xD405), (0x400E, "LDA", "abx", 0x436B),
        (0x4011, "STA", "aby", 0xD406), (0x4014, "DEX", "imp", None),
        (0x4015, "BPL", "rel", 0x3FEE),
    ]
    t.ins = {a: Ins(a, 0, m, mode, arg) for a, m, mode, arg in rows}
    data = t.data
    code = ["LDB #$06", "STB sd_rx+1", "LDX sd_rx",
            f"LDA {data(0x4353)},X", "STA sd_ry+1",
            f"LDA {data(0x439F)},X", "LDX sd_ry", "STA XSID_BASE+0,X",
            "LDX sd_rx", f"LDA {data(0x43A6)},X", "LDX sd_ry",
            "STA XSID_BASE+1,X", "LDB sd_rx+1", "CMPB #$03", "BPL L4014"]
    for source, reg in ((0x438A, 4), (0x4368, 5), (0x436B, 6)):
        code += ["LDX sd_rx", f"LDA {data(source)},X", "LDX sd_ry",
                 f"STA XSID_BASE+{reg},X"]
    code += ["DEC sd_rx+1", "BPL L3FEE"]
    t.out = ["before", "* $3FEC LDX imm 6"]
    for line in code:
        if line == "LDX sd_rx" and "L3FEE" not in t.out:
            t.out.append("L3FEE")
        if line == "DEC sd_rx+1":
            t.out.append("L4014")
        t.out.append("        " + line)
    t.out += ["L4017", "* $4017 LDA abs 17384", "        LDA sd_m+$0768", "after"]
    return t


class SidCopyOptimiserTest(unittest.TestCase):
    def test_write_plan_and_exit(self):
        t = fixture()
        self.assertTrue(t.optimize_zak_sid_copy())
        begin = next(i for i, s in enumerate(t.out) if s.startswith("* native Zak"))
        end = t.out.index("L4017")
        lines = [s.strip() for s in t.out[begin + 1:end]]
        plan = []
        cursor = 0
        # Extract the native write plan; this is not an instruction executor.
        for index in range(6, -1, -1):
            self.assertEqual(lines[cursor:cursor + 3],
                             [f"LDB {t.data(0x4353 + index)}", "STB sd_ry+1", "LDX sd_ry"])
            cursor += 3
            pairs = [(0x439F, 0), (0x43A6, 1)]
            if index < 3:
                pairs += [(0x438A, 4), (0x4368, 5), (0x436B, 6)]
            for source, reg in pairs:
                self.assertEqual(lines[cursor:cursor + 2],
                                 [f"LDA {t.data(source + index)}", f"STA XSID_BASE+{reg},X"])
                plan.append((index, source + index, reg))
                cursor += 2
        self.assertEqual(len(plan), 23)  # two preceding tick writes remain untouched
        self.assertEqual(lines[cursor:], ["LDB #$00", "STB sd_rx+1", "CMPB #$03", "DEC sd_rx+1"])
        self.assertEqual(t.out[0], "before")
        self.assertEqual(t.out[end:], ["L4017", "* $4017 LDA abs 17384", "        LDA sd_m+$0768", "after"])
        self.assertFalse(any(s in t.out for s in ("L3FEE", "L4014")))
        rng = random.Random(23)
        for _ in range(1000):
            table = [rng.randrange(256) for _ in range(7)]
            values = {address: rng.randrange(256) for _, address, _ in plan}
            actual = [((0xFF40 + table[i] + reg) & 0xFFFF, values[source])
                      for i, source, reg in plan]
            expected = []
            for i in range(6, -1, -1):
                for source, reg in ((0x439F, 0), (0x43A6, 1)):
                    expected.append(((0xFF40 + table[i] + reg) & 0xFFFF, values[source + i]))
                if i < 3:
                    for source, reg in ((0x438A, 4), (0x4368, 5), (0x436B, 6)):
                        expected.append(((0xFF40 + table[i] + reg) & 0xFFFF, values[source + i]))
            self.assertEqual(actual, expected)

    def test_unknown_or_changed_code_is_untouched(self):
        changes = [lambda t: setattr(t, "lay", MMLayout),
                   lambda t: setattr(t.ins[0x3FEC], "arg", 7),
                   lambda t: t.roots.add(0x3FEE),
                   lambda t: t.ins.update({0x5000: Ins(0x5000, 0, "JSR", "abs", 0x4014)}),
                   lambda t: t.out.insert(3, "        PSHS CC"),
                   lambda t: t.out.pop(-3)]
        for change in changes:
            with self.subTest(change=change):
                t = fixture()
                change(t)
                before = t.out[:]
                self.assertFalse(t.optimize_zak_sid_copy())
                self.assertEqual(t.out, before)


if __name__ == "__main__":
    unittest.main()
