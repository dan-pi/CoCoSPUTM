#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Zak McKracken, played by a robot (PLAYTESTING.md). Only the way to his bedroom so far.

    python3 tools/coco3/playtest/zak.py /path/to/zak build/zak [--from N] [--to N]
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scumm2 import V_CURSOR, Stuck, make, play  # noqa: E402

VERBS = {"Push": (9, 0, 19), "Pull": (10, 0, 20), "Give": (3, 0, 21), "Open": (1, 6, 19), "Close": (2, 6, 20),
         "Read": (12, 6, 21), "Walk to": (13, 13, 19), "Pick up": (14, 13, 20), "What is": (15, 13, 21),
         "Put on": (6, 22, 19), "Take off": (7, 22, 20), "Use": (11, 22, 21), "Turn on": (4, 32, 19),
         "Turn off": (5, 32, 20), "Switch": (45, 32, 21)}
BREAK = 27


def start(r):
    """from switching on, past the intro, to Zak's bedroom"""
    for _ in range(60):
        r.run(300)
        if r.variable(V_CURSOR) == 1 and r.room():
            break
        r.key(BREAK)
    r.settle()
    r.keep("awake")


STAGES = [start]


def main():
    args = sys.argv[1:]
    option = lambda name: int(args[args.index(name) + 1]) if name in args else None
    r = make("zak", args[1], args[0], VERBS)
    if not play(r, STAGES, "build/playtest-zak", option("--from") or 0, option("--to")):
        sys.exit(1)


if __name__ == "__main__":
    main()
