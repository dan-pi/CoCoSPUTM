#!/usr/bin/env python3
"""The boot track (tools/coco3/mkdsk.py) as Disk BASIC's DOS runs it: its 18
sectors at $2600, OS first, then a jump to $2602. No game files needed.

    python3 tests/coco3/test_dos_boot.py

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "..", "tools", "coco3")]
import mkdsk  # noqa: E402
import mkgamedisks  # noqa: E402
import sim6809  # noqa: E402


def main():
    rng, bad = random.Random(1), 0
    for size in (1, 2, 255, 3263, 4584):
        program = bytes(rng.randrange(256) for _ in range(size - 1)) + b"\x39"      # RTS
        disk = mkdsk.Disk()
        mkdsk.write_boot_track(disk, mkdsk.write_decb_bin(
            [(0x4000, program[:size // 2]), (0x4000 + size // 2, program[size // 2:])],
            0x4000 + size - 1))
        c = sim6809.CPU()
        track = b"".join(disk.read_sector(mkdsk.BOOT_TRACK, 0, s) for s in range(1, 19))
        c.m[mkdsk.BOOT_AT:mkdsk.BOOT_AT + len(track)] = track
        c.s = 0x7F00
        c.call(mkdsk.BOOT_AT + 2)
        ok = track[:2] == b"OS" and bytes(c.m[0x4000:0x4000 + size]) == program
        print("ok  " if ok else "FAIL", size, "bytes")
        bad += not ok
    for start in (1, 2, 16, 17):
        raw = mkgamedisks.raw_tracks(True, start)
        if (mkdsk.BOOT_TRACK, 0) in raw or (mkgamedisks.DIR_TRACK, 0) in raw:
            print("FAIL raw data on a boot disk's own tracks")
            bad += 1
    print("%d failure(s)" % bad)
    return bad > 0


if __name__ == "__main__":
    sys.exit(main())
