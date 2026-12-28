#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Monkey Island's title with an MT-32 on the MIDI Maestro: is all it is sent well formed?

    python3 tests/coco3/test_mt32_sim.py /path/to/monkey build/monkey [OUT.mid]
"""
import os
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(here, "../../tools/coco3"), os.path.join(here, "../../tools/coco3/playtest")]
import mt32  # noqa: E402
import robot  # noqa: E402


def main():
    # the checks themselves first: a good SysEx, a bad one, a note, a stray byte
    good = [0xF0, 0x41, 0x10, 0x16, 0x12, 0x20, 0, 0, 0x41, 0x1F, 0xF7]
    t = mt32.Mt32([(0, b) for b in good + [0x91, 60, 100, 60, 0]])
    assert t.text == [(0, "A")] and not t.faults and t.notes == 1 and not t.on
    bad = good[:-2] + [0x1E, 0xF7]
    assert len(mt32.Mt32([(0, b) for b in [5] + bad]).faults) == 2
    r = robot.make(sys.argv[2], sys.argv[1], midi=True)
    r.run(2400)
    r.key(13)                                   # the copy protection: Enter goes on
    r.run(9000)
    heard = mt32.Mt32(r.midi_bytes())
    print(heard.report())
    if len(sys.argv) > 3:
        heard.save(sys.argv[3])
    return 0 if heard.notes > 100 and heard.sysex and not heard.faults and heard.most <= 32 else 1


if __name__ == "__main__":
    sys.exit(main())
