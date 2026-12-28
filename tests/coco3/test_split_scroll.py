#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""On an NTSC and on a PAL machine: does the engine know which it is, and is the picture's sideways
offset switched on at its first line and off after its last? Maniac Mansion, with its opening scroll.

    python3 tests/coco3/test_split_scroll.py /path/to/maniac build/mm
"""
import os
import sys

sys.path[:0] = [os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../tools/coco3/playtest")]
import maniac  # noqa: E402
from scumm2 import make  # noqa: E402

EARLY, LATE = 2, 1


def main():
    good = True
    for pal, blank in (False, 63), (True, 113):         # (lines from the vertical sync to row 0)
        r = make("mm", sys.argv[2], sys.argv[1], maniac.VERBS, pal=pal)
        r.run(1500)
        for x in 200, 238:
            r.tap(x, 125, 120)
        r.tap(290, 76)
        r.until(lambda: r.room() == 33, 6000)
        r.run(600)
        on, off = r.split_lines()
        top = blank + 16
        off = {k: n for k, n in off.items() if k > top + 8 and n > 5}   # (not the frame's start, nor a room change)
        on = {k: n for k, n in on.items() if n > 5}
        fine = r.byte("_video_50hz") == pal and on and off
        fine = fine and all(-EARLY <= k - top <= LATE for k in on) and all(-EARLY <= k - top - 128 <= LATE for k in off)
        print("PAL " if pal else "NTSC", "ok  " if fine else "FAIL", "50 Hz:", r.byte("_video_50hz"),
              f"on at {sorted(on)} (picture from {top}), off at {sorted(off)} (to {top + 128})")
        good = good and fine
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
