# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Static MM swap checks; no game data or CPU execution is required."""
import random
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools" / "coco3"))
from sid6502 import Ins, MMLayout, Translator, ZakLayout


def fixture():
    t = Translator.__new__(Translator)
    t.lay = MMLayout
    t.core_data = set()
    t.roots = {0x481B}
    t.ins = {0x51A5: Ins(0x51A5, 0, "CPX", "imm", 3),
             0x51A7: Ins(0x51A7, 0, "BPL", "rel", 0x51C5),
             0x52CF: Ins(0x52CF, 0, "RTS", "imp", None)}
    t.out = ["before", "L51A5", "* $51A5 CPX imm 3", "        LDB sd_rx+1",
             "        CMPB #$03", "* $51A7 BPL rel 20933", "        BCS X37",
             "        ORCC #$01", "        BRA X38", "X37 ANDCC #$FE", "X38",
             "        BPL L51C5"]
    pairs = []
    for k in range(21):
        a, left, right = 0x51A9 + k * 14, 0x4760 + k * 7, 0x5168 + k * 3
        pairs.append((left, right))
        rows = [(a, "LDA", "abx", left), (a + 3, "PHA", "imp", None),
                (a + 4, "LDA", "aby", right), (a + 7, "STA", "abx", left),
                (a + 10, "PLA", "imp", None), (a + 11, "STA", "aby", right)]
        for addr, op, mode, arg in rows:
            t.ins[addr] = Ins(addr, 0, op, mode, arg)
        if a == 0x51C5:
            t.out.append("L51C5")
        t.out.append(f"* ${a:04X} LDA abx {left}")
        l, r = t.data(left), t.data(right)
        t.out += ["        LDX sd_rx", f"        LDA {l},X", "        PSHS A",
                  "        LDX sd_ry", f"        LDA {r},X", "        LDX sd_rx",
                  f"        STA {l},X", "        PULS A", "        TSTA",
                  "        LDX sd_ry", f"        STA {r},X"]
    t.out += ["* $52CF RTS imp", "        RTS", "* $52D0 PHA imp", "after"]
    return t, pairs


class MmSwapOptimiserTest(unittest.TestCase):
    def test_native_plan_and_boundaries(self):
        t, pairs = fixture()
        old_prefix = t.out[2:12]
        self.assertTrue(t.optimize_mm_state_swaps())
        begin = next(i for i, line in enumerate(t.out) if line.startswith("* native MM"))
        self.assertEqual(t.out[:begin], ["before", "L51A5"])
        self.assertEqual(t.out[begin + 1:begin + 4],
                         ["        PSHS Y", "        LDX sd_rx", "        LDY sd_ry"])
        self.assertEqual(t.out[begin + 4:begin + 14], old_prefix)
        cursor = begin + 14
        for k, (left, right) in enumerate(pairs):
            if k == 2:
                self.assertEqual(t.out[cursor], "L51C5")
                cursor += 1
            l, r = t.data(left), t.data(right)
            self.assertEqual(t.out[cursor:cursor + 4],
                             [f"        LDA {l},X", f"        LDB {r},Y",
                              f"        STB {l},X", f"        STA {r},Y"])
            cursor += 4
        self.assertEqual(t.out[cursor:], ["        LDX sd_ry", "        LDB sd_rx+1",
                                          "        TSTA", "        PULS Y",
                                          "* $52CF RTS imp", "        RTS",
                                          "* $52D0 PHA imp", "after"])
        self.assertFalse(any("XSID_BASE" in line for line in t.out))

    def test_swap_access_contract(self):
        # Algorithm-level RAM contract, not an instruction emulator. The
        # native plan above must read both bytes before writing left/right.
        _, pairs = fixture()
        rng = random.Random(24)
        for x in range(7):
            chosen = pairs if x < 3 else pairs[2:]
            for _ in range(100):
                y = rng.randrange(256)
                memory = {a: rng.randrange(256) for a in range(0x4700, 0x5600)}
                original, native = memory.copy(), memory.copy()
                old_trace, new_trace = [], []
                for left, right in chosen:
                    a = original[left + x]
                    old_trace.append(("R", left + x, a))
                    b = original[right + y]
                    old_trace.append(("R", right + y, b))
                    original[left + x] = b
                    old_trace.append(("W", left + x, b))
                    original[right + y] = a
                    old_trace.append(("W", right + y, a))
                    aa, bb = native[left + x], native[right + y]
                    new_trace += [("R", left + x, aa), ("R", right + y, bb)]
                    native[left + x], native[right + y] = bb, aa
                    new_trace += [("W", left + x, bb), ("W", right + y, aa)]
                self.assertEqual(original, native)
                self.assertEqual(old_trace, new_trace)

    def test_unsafe_variants_are_unchanged(self):
        changes = [lambda t: setattr(t, "lay", ZakLayout),
                   lambda t: setattr(t.ins[0x51A5], "arg", 4),
                   lambda t: setattr(t.ins[0x51B0], "arg", 0x4700),
                   lambda t: t.roots.add(0x51C5),
                   lambda t: t.ins.update({0x5000: Ins(0x5000, 0, "JSR", "abs", 0x51C5)}),
                   lambda t: t.out.insert(15, "        PSHS CC"),
                   lambda t: t.out.insert(-3, "        ORCC #$01")]
        for change in changes:
            t, _ = fixture()
            change(t)
            before = t.out[:]
            self.assertFalse(t.optimize_mm_state_swaps())
            self.assertEqual(t.out, before)


if __name__ == "__main__":
    unittest.main()
