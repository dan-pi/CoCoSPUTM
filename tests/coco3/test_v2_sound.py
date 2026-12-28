#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Zak and Maniac Mansion with a Speech/Sound Cartridge, then an xSID: do sounds start, and does the
chip get them? (The disks once had none on them, and every replay was as good as without.)

    python3 tests/coco3/test_v2_sound.py mm /path/to/maniac build/mm
"""
import os
import sys

sys.path[:0] = [os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../tools/coco3/playtest")]
import maniac  # noqa: E402
import zak  # noqa: E402
from scumm2 import make  # noqa: E402


def main():
    game, folder, build = sys.argv[1:4]
    good = True
    for chip in "SSC", "xSID":
        r = make(game, build, folder, (maniac if game == "mm" else zak).VERBS, sid=chip == "xSID")
        r.run(200)
        count = r.core.fs_sid_count if chip == "xSID" else r.core.fs_ssc_count
        before, started = count(), set()
        r.run(1300)
        if game == "mm":
            for x in 200, 238:
                r.tap(x, 125, 120)
            r.tap(290, 76)
        for _ in range(400):
            r.run(10)
            if r.byte("_effect_id") != 255:
                started.add(r.byte("_effect_id"))
        fine = started and count() - before > 100
        print("ok  " if fine else "FAIL", chip, "sounds", sorted(started), "bytes", count() - before)
        good = good and fine
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
