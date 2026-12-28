# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Compile-only memory-layout checks; no emulator dependency."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools" / "coco3"))
from check_engine_map import check_map, validate_sections


class EngineMapTest(unittest.TestCase):
    def test_exact_boundaries_and_separate_banks(self):
        result = validate_sections([
            ("start", 0x6000, 14), ("code", 0x600E, 0x1FF2),
            ("code_lo", 0x0600, 0x1000), ("bss_lo", 0x1600, 0xA00),
            ("rodata", 0xE000, 0x100), ("bss", 0xE100, 0x1D00),
            ("code_b0", 0x2000, 0x4000), ("code_b1", 0x2000, 0x4000),
            ("program_end", 0xFE00, 0)])
        self.assertTrue(all(free == 0 for _, _, free in result.values()))

    def test_overflow_and_reserved_stack(self):
        for section in [("code_b3", 0x2000, 0x4001),
                        ("bss", 0xF4F1, 0x9B6),  # MM overflow found by integration build
                        ("code", 0x6000, 0x2001), ("bss_lo", 0x1F00, 0x101),
                        ("code_lo", 0x05FF, 1), ("unknown", 0xE000, 0)]:
            with self.subTest(section=section), self.assertRaises(ValueError):
                validate_sections([section])

    def test_read_map_and_empty_rejection(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "engine.map"
            path.write_text("Section: code_b3 (gfx.o) load at 2000, length 3F00\n"
                            "Section: bss (vm.o) load at E000, length 1000\n")
            self.assertEqual(check_map(path)["code_b3"], (0x3F00, 0x4000, 0x100))
            path.write_text("Symbol: unrelated = 0000\n")
            with self.assertRaises(ValueError):
                check_map(path)


if __name__ == "__main__":
    unittest.main()
