# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""A compiler failure must not reuse stale engine assembly; no toolchain needed."""
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]


@unittest.skipUnless(shutil.which("make"), "requires make")
class EngineCompileTest(unittest.TestCase):
    def test_failed_compile_removes_stale_outputs_for_both_rules(self):
        with tempfile.TemporaryDirectory() as directory:
            build = Path(directory) / "build"
            for name in ("vm", "engine_bank"):
                with self.subTest(source=name):
                    target = build / "m5" / "eng-zak" / "s" / (name + ".s")
                    obj = target.with_suffix(".o")
                    target.parent.mkdir(parents=True, exist_ok=True)
                    for path in (target, obj):
                        path.write_text("stale compiler output\n")
                        os.utime(path, (1, 1))
                    result = subprocess.run(
                        ["make", "-f", "Makefile.coco3", str(target),
                         "GAME=zak", "BUILD=" + str(build), "CMOC=false"],
                        cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                        text=True)
                    self.assertNotEqual(result.returncode, 0, result.stdout)
                    self.assertIn("false --coco", result.stdout)
                    self.assertFalse(target.exists(), result.stdout)
                    self.assertFalse(obj.exists(), result.stdout)


if __name__ == "__main__":
    unittest.main()
