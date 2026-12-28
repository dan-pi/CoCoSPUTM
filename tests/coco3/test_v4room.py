#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""src/v4_room.h (the engine's v4 block finder and box scaling), built for the
PC and checked against ScummVM's rules: on made-up data, and on every room of
the game if MONKEY_DIR names its folder (no game data is kept here).
"""

import ctypes
import os
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
sys.path.insert(0, os.path.join(ROOT, "tools", "coco3"))
import v4data  # noqa: E402

SHIM = r"""
#include <stddef.h>
#include "v4_room.h"
static const uint8_t *base;
#define V4_AT(o) (base + (o))
uint16_t find(const uint8_t *room, char t0, char t1, int id)
{
  uint16_t size = (uint16_t)(room[0] | (room[1] << 8));
  base = room;
  V4_FIND_BLOCK_BODY(size, V4_HEADER)
}
unsigned scale(unsigned word, const unsigned char *sa, int y)
{
  return v4_word_scale((uint16_t)word, (const v4_scale_slot *)sa, (int16_t)y);
}
"""


def block(tag, body):
    return struct.pack("<I", 6 + len(body)) + tag.encode() + body


def scummvm_scale(word, slots, y):
    """getScale and getScaleFromSlot (x1 == x2 == 0, as rooms' are)."""
    if not word & 0x8000:
        return word if 0 < word <= 255 else 255
    n = word & 0x7FFF
    if n >= len(slots):
        return 255
    s1, y1, s2, y2 = slots[n]
    if y1 == y2:
        return 255
    num, den = (s2 - s1) * (max(y, 0) - y1), y2 - y1
    q = abs(num) // abs(den)            # C division truncates towards 0
    return min(255, max(1, (q if (num < 0) == (den < 0) else -q) + s1))


class V4RoomTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        src, lib = os.path.join(cls.tmp.name, "shim.c"), os.path.join(cls.tmp.name, "shim.so")
        with open(src, "w") as f:
            f.write(SHIM)
        subprocess.check_call(["gcc", "-shared", "-fPIC", "-O1", "-Wall", "-I" + os.path.join(ROOT, "src"),
                               src, "-o", lib])
        cls.lib = ctypes.CDLL(lib)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def find(self, room, tag, number=-1):
        return self.lib.find(room, ord(tag[0]), ord(tag[1]), number)

    def scale(self, word, slots, y):
        sa = b"".join(bytes(s) for s in slots[:3]).ljust(12, b"\0")
        return self.lib.scale(word, sa, y)

    def test_find(self):
        parts = [block("HD", bytes(6)), block("LS", b"\xc8code"), block("LS", b"\xc9more"), block("EN", b"in")]
        room = block("RO", b"".join(parts))
        self.assertEqual(self.find(room, "HD"), 6)
        self.assertEqual(self.find(room, "LS", 201), 6 + len(parts[0]) + len(parts[1]))
        self.assertEqual(self.find(room, "EN"), len(room) - len(parts[3]))
        self.assertEqual(self.find(room, "LS", 202), 0)
        self.assertEqual(self.find(room, "EX"), 0)
        self.assertEqual(self.find(block("RO", struct.pack("<I", 0) + b"EN"), "EN"), 0)  # not a block

    def test_scale(self):
        slots = [(255, 110, 128, 75), (100, 20, 200, 140), (50, 7, 50, 7)]
        for word in (1, 80, 255, 0x8000, 0x8001, 0x8002, 0x8007):
            for y in range(-20, 200):
                self.assertEqual(self.scale(word, slots, y), scummvm_scale(word, slots, y), (word, y))

    @unittest.skipUnless(os.environ.get("MONKEY_DIR"), "MONKEY_DIR not set")
    def test_game(self):
        game = v4data.Game(os.environ["MONKEY_DIR"])
        rooms = scripts = boxes = 0
        for number in game.picture_rooms():
            r = game.split_room(number)
            # the room as the engine is to hold it: core and local scripts
            room = block("RO", r["core"] + b"".join(r["scripts"].values()))
            rooms += 1
            for n, ls in r["scripts"].items():
                at = self.find(room, "LS", n)
                self.assertEqual(room[at:at + len(ls)], ls, (number, n))
                scripts += 1
            found = {}
            for tag in ("BX", "SA", "EN", "EX"):
                at = self.find(room, tag)
                if at:
                    self.assertEqual(room[at + 4:at + 6], tag.encode())
                    found[tag] = room[at + 6:at + struct.unpack_from("<I", room, at)[0]]
            self.assertIn("EN", found, number)
            sa = found.get("SA", b"")
            slots = [struct.unpack_from("<4H", sa, i) for i in range(0, len(sa) - 7, 8)]
            self.assertFalse(any(any(s) for s in slots[3:]), (number, "a fourth slot"))
            self.assertLessEqual(max((v for s in slots for v in s), default=0), 255, number)
            slots = (slots + [(0, 0, 0, 0)] * 3)[:3]
            bx = found.get("BX", b"\0")
            for i in range(bx[0]):
                word = struct.unpack_from("<H", bx, 1 + 20 * i + 18)[0]
                boxes += 1
                for y in range(0, 200):
                    self.assertEqual(self.scale(word, slots, y), scummvm_scale(word, slots, y), (number, i, y))
        print(f"\n{rooms} rooms, {scripts} local scripts, {boxes} boxes checked", file=sys.stderr)


if __name__ == "__main__":
    unittest.main()
