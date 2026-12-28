#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""M0 checks: run build/coco3/m0/M0.DSK in the headless harness and verify
what the program did to the machine.

Exits non-zero on the first failure. Run with: make -f Makefile.coco3 test
"""

import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "coco3"))

import coco3sim  # noqa: E402

BUILD = os.path.join(ROOT, os.environ.get("SPUTM_BUILD", os.path.join("build", "coco3")), "m0")
EXPECTED_PALETTE = [0x00, 0x08, 0x10, 0x18, 0x20, 0x28, 0x22, 0x38,
                    0x07, 0x0F, 0x12, 0x1B, 0x27, 0x2D, 0x36, 0x3F]
BLK_MODULES, BLK_STAGING, BLK_SCREEN = 0x18, 0x39, 0x00
MARKER_Y = 180

failures = 0


def check(cond, message):
    global failures
    print(("ok   " if cond else "FAIL ") + message)
    if not cond:
        failures += 1


def symbol(map_path, name):
    pattern = re.compile(rf"^Symbol: {re.escape(name)} \([^)]*\) = ([0-9A-F]{{4}})$")
    with open(map_path, encoding="latin-1") as f:
        for line in f:
            m = pattern.match(line.strip())
            if m:
                return int(m.group(1), 16)
    raise KeyError(name)


def marker_x(machine):
    """Left edge, in pixels, of the yellow (colour 14) marker on its row."""
    row = BLK_SCREEN * 0x2000 + MARKER_Y * 256
    for x in range(160):
        if machine.ram[row + x] == 0xEE:
            return x * 2
    return None


def main():
    module = open(os.path.join(BUILD, "m0module.raw"), "rb").read()
    jiffies_addr = symbol(os.path.join(BUILD, "m0main.map"), "_jiffies")

    machine = coco3sim.Machine()
    sim = coco3sim.Sim(machine)
    sim.boot_like_disk_basic()
    _segs, exec_addr = sim.loadm(
        coco3sim.read_dsk_file(os.path.join(BUILD, "M0.DSK"), "SPUTM.BIN"))
    sim.start(exec_addr)

    sim.run_frames(200)                # (clearing the 51K screen takes a while)
    j100 = machine.read_byte(jiffies_addr)
    x100 = marker_x(machine)
    sim.run_frames(20)
    j120 = machine.read_byte(jiffies_addr)
    x120 = marker_x(machine)

    check(machine.init0 & 0x40 != 0, "MMU enabled")
    check(machine.init0 & 0x80 == 0, "GIME in CoCo 3 mode")
    check(machine.io[0x98] == 0x80 and machine.io[0x99] == 0x3E, "video mode 320x200x16")
    check(machine.palette == EXPECTED_PALETTE, "room palette loaded")
    check(machine.mmu[1] == BLK_MODULES, "code window holds the module block")

    home = bytes(machine.ram[BLK_MODULES * 0x2000:BLK_MODULES * 0x2000 + len(module)])
    check(home == module, "module copied to its home block intact")
    staging = machine.ram[BLK_STAGING * 0x2000:(BLK_STAGING + 1) * 0x2000]
    check(not any(staging), "staging copy at block $39 wiped")

    check(machine.irq_mask == 0x08 and machine.init0 & 0x20, "vsync IRQ enabled")
    check((j120 - j100) & 0xFF == 20, f"jiffies advanced 20 in 20 frames (got {(j120 - j100) & 0xFF})")
    check(x100 is not None and x120 is not None, "marker visible")
    if x100 is not None and x120 is not None:
        check(x120 - x100 == 40, f"marker moved 2 pixels per frame (moved {x120 - x100} in 20)")

    # The module drew a white (15) frame at (100,30): row 30, byte 50.
    frame_byte = machine.ram[BLK_SCREEN * 0x2000 + 30 * 256 + 50]
    check(frame_byte == 0xFF, "module drew its frame using its initialised global")

    print(f"{failures} failure(s)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
