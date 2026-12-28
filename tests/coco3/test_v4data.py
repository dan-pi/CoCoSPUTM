#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""v4data.py on a made-up game (no game data needed)."""

import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "coco3"))
import v4data  # noqa: E402


def block(tag, body):
    return struct.pack("<I", 6 + len(body)) + tag.encode() + body


class V4DataTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        parts = [block("HD", bytes(6)), block("BM", b"picture"), block("OI", struct.pack("<H", 300) + b"img"),
                 block("LS", bytes([200]) + b"code"), block("EN", b"entry")]
        ro = block("RO", b"".join(parts))
        script = block("SC", b"\x00global")
        lf = block("LF", struct.pack("<H", 7) + ro + script)
        lec = block("LE", block("FO", bytes(1)) + lf)
        index = block("0S", struct.pack("<H", 2) + struct.pack("<BI", 0, 0) + struct.pack("<BI", 7, len(ro)))
        index += block("0N", struct.pack("<H", 0)) + block("0C", struct.pack("<H", 0))
        for name, data in (("DISK01.LEC", bytes(b ^ 0x69 for b in lec)), ("000.LFL", index)):
            with open(os.path.join(self.tmp.name, name), "wb") as f:
                f.write(data)
        self.parts, self.script = parts, script

    def tearDown(self):
        self.tmp.cleanup()

    def test_room_split(self):
        game = v4data.Game(self.tmp.name)
        r = game.split_room(7)
        self.assertEqual(r["core"], self.parts[0] + self.parts[4])
        self.assertEqual(r["picture"], self.parts[1])
        self.assertEqual(r["images"], {300: self.parts[2]})
        self.assertEqual(r["scripts"], {200: self.parts[3]})

    def test_global_script(self):
        game = v4data.Game(self.tmp.name)
        self.assertEqual(game.resource("SC", 1), self.script)
        self.assertIsNone(game.resource("SC", 0))

    def test_bad_size(self):
        with self.assertRaises(v4data.DataError):
            list(v4data.blocks(struct.pack("<I", 99) + b"RO"))


if __name__ == "__main__":
    unittest.main()
