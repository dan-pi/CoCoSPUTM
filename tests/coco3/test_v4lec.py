#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""The engine's .LEC reader (v4_lec_core.h), built for the PC and run over the
game's own files if MONKEY_DIR names their folder (no game data is kept here).
Every script, costume, sound and room is checked against v4data.py's reading.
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
#include <string.h>
#include <stdint.h>
static const uint8_t *files[16]; static uint32_t sizes[16];
static uint8_t tab[4096], obj[4096], out[65536];
static int rd(int f, uint32_t at, uint8_t *d, uint16_t n)
{
  if (f > 15 || !files[f] || at > sizes[f] || n > sizes[f] - at) return 0;
  memcpy(d, files[f] + at, n); return 1;
}
#define V4_READ(file, at, dst, n) rd(file, at, dst, n)
#define V4_TAB_GET(at, dst, n) memcpy(dst, tab + (at), n)
#define V4_TAB_PUT(at, src, n) memcpy(tab + (at), src, n)
#define V4_OBJ_PUT(at, src, n) memcpy(obj + (at), src, n)
#define V4_OUT(at, src, n) memcpy(out + (at), src, n)
#include "v4_lec_core.h"
void give(int f, const uint8_t *d, uint32_t n) { files[f] = d; sizes[f] = n; }
int load(void) { return v4_index_load(); }
int find(int kind, int id) { return v4_find((uint8_t)kind, (uint8_t)id); }
int copy(uint8_t *to) { int ok = v4_copy(); memcpy(to, out, v4_found.length); return ok; }
void objects(uint8_t *to) { memcpy(to, obj, sizeof obj); }
"""


def v3_layout(lec, blocks, max_objects=64, budget=0xC500, small=256, spare=0x240):
    """A room as the loader is to lay it out (v4_lec_core.h), and the object
    images left out and in all. A picture that is there twice is kept once."""
    word = lambda at: struct.unpack_from("<H", lec, at)[0]
    blocks = list(blocks)
    hd = next(q for t, q, m in blocks if t == "HD")
    codes = [(q, m) for t, q, m in blocks if t == "OC"][:max_objects]
    images = [(q, m) for t, q, m in blocks if t == "OI" and m > 10]
    n = len(codes)
    body, picture = b"", 0
    for t, q, m in blocks:
        if t not in ("OI", "OC"):
            if t == "BM":
                picture = 29 + 4 * n + len(body) + 6
            body += lec[q:q + m]
    total = 29 + 4 * n + len(body) + sum(m for _q, m in codes)
    at, image_of, used, out = 29 + 4 * n + len(body), {}, 0, 0
    kept = {}
    for q, m in images:
        if m >= small and lec[q + 8:q + m] in kept:
            image_of[word(q + 6)] = kept[lec[q + 8:q + m]]
        elif len(image_of) < max_objects and total + used + m + spare * (m >= small) <= budget:
            kept[lec[q + 8:q + m]] = at + 8
            body += lec[q:q + m]
            image_of[word(q + 6)] = at + 8
            at, used = at + m, used + m
        else:
            out += 1
    first = at + 2
    image_table, code_table = b"", b""
    for q, m in codes:
        code = bytearray(lec[q:q + m])
        struct.pack_into("<H", code, 2, m - 2)
        code[18] -= 2
        p = 19
        while code[p]:
            struct.pack_into("<H", code, p + 1, struct.unpack_from("<H", code, p + 1)[0] - 2)
            p += 3
        image_table += struct.pack(">H", image_of.get(word(q + 6), first))
        code_table += struct.pack("<H", at + 2)
        body, at = body + bytes(code), at + m
    head = bytearray(29)
    struct.pack_into(">H", head, 0, at)
    struct.pack_into(">HH", head, 4, word(hd + 6), word(hd + 8))
    struct.pack_into(">H", head, 10, picture)
    head[20] = n
    return bytes(head) + image_table + code_table + body, (out, len(images))


@unittest.skipUnless(os.environ.get("MONKEY_DIR"), "MONKEY_DIR not set")
class V4LecTest(unittest.TestCase):
    def test_game(self):
        path = os.environ["MONKEY_DIR"]
        game = v4data.Game(path)
        names = {n.lower(): os.path.join(path, n) for n in os.listdir(path)}
        with tempfile.TemporaryDirectory() as tmp:
            src, so = os.path.join(tmp, "s.c"), os.path.join(tmp, "s.so")
            with open(src, "w") as f:
                f.write(SHIM)
            subprocess.check_call(["gcc", "-shared", "-fPIC", "-O1", "-Wall", "-Wno-unused-function",
                                   "-I" + os.path.join(ROOT, "src", "platform", "coco3"), src, "-o", so])
            lib = ctypes.CDLL(so)
            data = [open(names["000.lfl"], "rb").read()]
            data += [bytes(b ^ 0x69 for b in open(names[f"disk{d:02d}.lec"], "rb").read()) for d in range(1, 5) if f"disk{d:02d}.lec" in names]
            for i, d in enumerate(data):
                lib.give(i, d, len(d))
            self.assertEqual(lib.load(), 1)
            objects = ctypes.create_string_buffer(4096)
            lib.objects(objects)
            for i, (cls, state) in enumerate(game.objects):
                self.assertEqual(objects.raw[4 * i:4 * i + 4], cls.to_bytes(3, "little") + bytes([state]), i)

            def get(kind, number):
                n = lib.find(kind, number)
                if not n:
                    return None
                buf = ctypes.create_string_buffer(65536)
                self.assertEqual(lib.copy(buf), 1, (kind, number))
                return buf.raw[:n]

            counts = []
            for kind, tag in enumerate(("SC", "SO", "CO")):
                got = 0
                for number, (room, _o) in enumerate(game.index[tag]):
                    want = game.resource(tag, number) if room else None
                    if want is not None and (want[4:6] != tag.encode() or len(want) > 0xff00):
                        want = None
                    self.assertEqual(get(kind, number), want, (tag, number))
                    got += want is not None
                counts.append(got)
            largest = pictured = imaged = 0
            for room in game.picture_rooms():
                disk, lec, p, _n = game.rooms[room]
                if disk > 4:                   # (the Roland upgrade's)
                    continue
                ro = p + 8
                size = struct.unpack_from("<I", lec, ro)[0]
                want, shown = v3_layout(lec, v4data.blocks(lec, ro + 6, ro + size))
                self.assertEqual(get(3, room), want, room)
                pictured += shown[0]
                imaged += shown[1]
                largest = max(largest, len(want))
        print(f"\n{counts[0]} scripts, {counts[1]} sounds, {counts[2]} costumes, "
              f"{len(game.picture_rooms())} rooms (largest {largest}; {pictured} of "
              f"{imaged} object images left out for want of room)", file=sys.stderr)


if __name__ == "__main__":
    unittest.main()
