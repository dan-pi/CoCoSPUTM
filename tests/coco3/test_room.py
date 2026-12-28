#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""M4: the 6809 room decoders against tools/coco3/roomgfx.py.

Calls room_decode, room_decode_mask, room_blit and text_draw from
build/coco3/m4/SPUTM.BIN in the headless harness on real rooms. The game
data isn't in the repository: set SPUTM_ZAK_DATA and/or SPUTM_MM_DATA to
gameconv.py's output folders (the test is skipped for a game without one).
SPUTM_ROOMS limits the rooms checked (a comma list; default: a sample).
"""

import os
import re
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
sys.path.insert(0, os.path.join(ROOT, "tools", "coco3"))
import coco3sim  # noqa: E402
import roomgfx  # noqa: E402

BUILD = os.path.join(ROOT, os.environ.get("SPUTM_BUILD", os.path.join("build", "coco3")), "m4")
HEAP = 0x20
BITMAP = 0x0E
MASK = 0x16
SCREEN = 0x00
SENTINEL = 0x7FF0
STACK = 0x7E00


def symbols():
    out = {}
    with open(os.path.join(BUILD, "SPUTM.map")) as f:
        for line in f:
            m = re.search(r"Symbol: (\S+) .*= ([0-9A-F]{4})", line)
            if m:
                out[m.group(1)] = int(m.group(2), 16)
    return out


class Coco:
    def __init__(self):
        self.m = coco3sim.Machine()
        self.sim = coco3sim.Sim(self.m)
        self.sim.boot_like_disk_basic()
        with open(os.path.join(BUILD, "SPUTM.BIN"), "rb") as f:
            self.sim.loadm(f.read())
        self.m.init0 = 0x4C
        self.sym = symbols()

    def call(self, name, *args, limit=60_000_000):
        sp = STACK - 2 - 2 * len(args)
        m = self.m
        m.write_word(sp, SENTINEL)
        for i, a in enumerate(args):
            m.write_word(sp + 2 + 2 * i, a & 0xFFFF)
        self.sim.start(self.sym[name], sp)
        self.sim.cpu.set_cc(0x50)
        cpu = self.sim.cpu
        start = cpu.cycles
        while cpu.program_counter.value != SENTINEL:
            self.sim.step()
            if cpu.cycles - start > limit:
                raise RuntimeError(f"{name} did not return")
        self.cycles = cpu.cycles - start
        return cpu.accu_d.value

    def block(self, b, length=0x2000):
        return bytes(self.m.ram[b * 0x2000:b * 0x2000 + length])

    def put(self, b, data):
        self.m.ram[b * 0x2000:b * 0x2000 + len(data)] = data


def strips_of(coco, n):
    out = bytearray()
    for s in range(n):
        b = BITMAP + s // 16
        off = (s % 16) * 512
        out += coco.m.ram[b * 0x2000 + off:b * 0x2000 + off + 512]
    return bytes(out)


def sample(game_dir):
    rooms = dict(roomgfx.room_files(game_dir))
    want = os.environ.get("SPUTM_ROOMS")
    if want:
        return {int(r): rooms[int(r)] for r in want.split(",") if int(r) in rooms}
    by_width = sorted(rooms, key=lambda r: (-roomgfx.Room(rooms[r]).width, r))
    pick = by_width[:2] + sorted(rooms)[:2]
    return {r: rooms[r] for r in dict.fromkeys(pick)}


@unittest.skipUnless(os.path.exists(os.path.join(BUILD, "SPUTM.BIN")), "build m4 first")
class RoomTest(unittest.TestCase):
    def check_game(self, env):
        game_dir = os.environ.get(env)
        if not game_dir:
            self.skipTest(f"{env} not set")
        for r, data in sample(game_dir).items():
            with self.subTest(room=r):
                room = roomgfx.Room(data)
                coco = Coco()
                coco.put(HEAP, data + bytes(roomgfx.PAD))
                strips = room.width // 8
                end = coco.call("_room_decode", HEAP, room.image, 0, 0, room.width, 128)
                cols, py_end = roomgfx.decode_rle(data, room.image, room.width, 128)
                self.assertEqual(strips_of(coco, strips), roomgfx.strips(cols))
                self.assertEqual(end, py_end)
                decode_cycles = coco.cycles
                coco.call("_room_decode_mask", HEAP, room.mask_at, strips)
                mask = roomgfx.decode_mask(data, room.mask_at, strips)
                got = coco.block(MASK, 0x4000)[:len(mask)]
                self.assertEqual(got, mask)
                for x, y, w, h, img, _id in room.objects():
                    if img and w and h and x < strips and y < 16:
                        coco.call("_room_decode", HEAP, img, x, y * 8, w * 8, h * 8)
                full = roomgfx.strips(roomgfx.render(room, True))
                self.assertEqual(strips_of(coco, strips), full)
                self.assertEqual(coco.call("_room_strip_sum", strips), roomgfx.checksum(full))
                # the play area of the screen: camera at the far right
                cam = strips - 40
                coco.call("_room_blit", cam, SCREEN, 16, 0)
                screen = coco.block(SCREEN, 0xA000)
                for y in (0, 63, 127):
                    row = screen[(16 + y) * 256:(16 + y) * 256 + 160]
                    want = bytes(full[(cam + i) * 512 + y * 4 + j] for i in range(40) for j in range(4))
                    self.assertEqual(row, want, f"screen row {y}")
                print(f"  room {r}: {room.width} px, decode {decode_cycles / 1.789773e6:.2f} s, "
                      f"blit {coco.cycles / 1.789773e6 * 1000:.0f} ms")

    def test_zak(self):
        self.check_game("SPUTM_ZAK_DATA")

    def test_mm(self):
        self.check_game("SPUTM_MM_DATA")

    def test_text(self):
        coco = Coco()
        s = 0x7D00
        for i, c in enumerate(b"Hi\xfc"):
            coco.m.write_byte(s + i, c)
        coco.m.write_byte(s + 3, 0)
        coco.call("_text_draw", SCREEN, 2, 3, s, 15, 1)
        font = coco.m.ram[coco.m.phys(coco.sym["_font_data"]):][:1024]
        screen = coco.block(SCREEN, 0xA000)
        for ch_i, code in enumerate((ord("H"), ord("i"), 0x1C)):
            for line in range(8):
                g = font[code * 8 + line]
                want = bytes(((15 if g >> (7 - 2 * k) & 1 else 1) << 4) |
                             (15 if g >> (6 - 2 * k) & 1 else 1) for k in range(4))
                off = (3 * 8 + line) * 256 + (2 + ch_i) * 4
                self.assertEqual(screen[off:off + 4], want, f"char {ch_i} line {line}")


if __name__ == "__main__":
    unittest.main()
