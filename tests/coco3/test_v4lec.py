#!/usr/bin/env python3
"""The engine's .LEC reader (v4_lec_core.h), built for the PC and run over the
game's own files if MONKEY_DIR names their folder (no game data is kept here).
Every script, costume, sound and room is checked against v4data.py's reading."""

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
            data += [bytes(b ^ 0x69 for b in open(names[f"disk{d:02d}.lec"], "rb").read()) for d in range(1, 5)]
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
            largest = 0
            for room in game.picture_rooms():
                _d, lec, p, _n = game.rooms[room]
                ro = p + 8
                size = struct.unpack_from("<I", lec, ro)[0]
                body = b"".join(lec[q:q + m] for t, q, m in v4data.blocks(lec, ro + 6, ro + size)
                                if t not in ("BM", "OI"))
                want = struct.pack("<I", 6 + len(body)) + b"RO" + body
                self.assertEqual(get(3, room), want, room)
                largest = max(largest, len(want))
        print(f"\n{counts[0]} scripts, {counts[1]} sounds, {counts[2]} costumes, "
              f"{len(game.picture_rooms())} rooms (largest {largest})", file=sys.stderr)


if __name__ == "__main__":
    unittest.main()
