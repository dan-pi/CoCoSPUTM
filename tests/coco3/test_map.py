#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Mapping checks: run build/coco3/m2/MAPTEST.DSK (src/platform/coco3/m2/
m2_map_test.c) in the headless harness and report its results by name.

Run with: make -f Makefile.coco3 test
"""

import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "coco3"))

import coco3sim  # noqa: E402

BUILD = os.path.join(ROOT, os.environ.get("SPUTM_BUILD", os.path.join("build", "coco3")), "m2")
NAMES = [
    "map_init maps near data and the script module",
    "heap page 0 at $8000, 16K visible",
    "heap page 31 at $9F00, spans three blocks",
    "heap page 100 maps block 3 at offset $400, sets res_mapped",
    "map_ds_phys maps a physical address",
    "SAVE_DS / RESTORE_DS",
    "MAP_CS_DISKIO maps the diskio module",
    "SAVE_CS / RESTORE_CS",
    "auto-restore, early return, 16-bit result kept",
    "auto-restore, late return, 16-bit result kept",
    "auto-restore, return from inside a loop",
    "nested auto-restore (DS and CS) unwinds to the start",
    "inner function restored the outer function's mapping",
    "restore stack depth 3 inside the nested call",
    "restore stack empty afterwards",
]


def main():
    sym = {}
    pat = re.compile(r"^Symbol: (_\w+) \([^)]*\) = ([0-9A-F]{4})$")
    with open(os.path.join(BUILD, "MAPTEST.map"), encoding="latin-1") as f:
        for line in f:
            m = pat.match(line.strip())
            if m:
                sym[m.group(1)] = int(m.group(2), 16)

    m = coco3sim.Machine()
    sim = coco3sim.Sim(m)
    sim.boot_like_disk_basic()
    _segs, exec_addr = sim.loadm(coco3sim.read_dsk_file(os.path.join(BUILD, "MAPTEST.DSK"), "SPUTM.BIN"))
    sim.start(exec_addr)
    for _ in range(60):
        sim.run_frames(5)
        if m.read_byte(sym["_map_test_done"]) == 0xA5:
            break

    failures = 0
    if m.read_byte(sym["_map_test_done"]) != 0xA5:
        print("FAIL test program did not finish")
        failures += 1
    count = m.read_byte(sym["_map_test_count"])
    if count != len(NAMES):
        print(f"FAIL expected {len(NAMES)} results, got {count}")
        failures += 1
    for i in range(min(count, len(NAMES))):
        ok = m.read_byte(sym["_map_test_result"] + i) == 1
        print(("ok   " if ok else "FAIL ") + NAMES[i])
        failures += not ok
    print(f"{failures} failure(s)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
