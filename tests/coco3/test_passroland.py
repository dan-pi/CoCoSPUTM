#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""passroland.py's cutting and rewriting of Roland tracks, on made-up ones
(no game data): what the reference player sends must say the same.
"""
import os
import random
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "coco3"))
import passroland as pr  # noqa: E402


def made_up(rng, channels=(1, 2, 3, 9), end=0):
    out, on = bytearray(), []
    for _ in range(300):
        k, ch = rng.random(), rng.choice(channels)
        if k < 0.4:
            n = rng.randint(30, 90)
            out += bytes([0x90 | ch, n, rng.randint(1, 127)])
            on.append((ch, n))
        elif k < 0.7 and on:
            c, n = on.pop(rng.randrange(len(on)))
            out += bytes([0x80 | c, n, 0])
        elif k < 0.8:
            out += bytes([0xB0 | ch, rng.choice([7, 10]), rng.randint(0, 127)])
        elif k < 0.85:
            out += bytes([0xC0 | ch, rng.randint(0, 127)])
        elif k < 0.9:
            out.append(0xA0 | rng.randint(0, 15))
        d = rng.randint(1, 400)
        out += bytes([0xF1, d - 256]) if d > 255 else bytes([0xF0, d])
    return bytes(out) + (b"\xff" if end else b"\xf0\x00")


class PassRoland(unittest.TestCase):
    def test_rewrite(self):
        rng = random.Random(1)
        for i in range(50):
            t = made_up(rng, end=i & 1)
            evs, length, end = pr.events(t)
            self.assertEqual(end, 0xFF if i & 1 else 0)
            self.assertEqual(pr.events(pr.track_of(evs, length, end)), (evs, length, end))

    def test_channels(self):
        t = made_up(random.Random(2), (0, 1, 4))
        a, b = pr.events(t), pr.events(pr.up_a_channel(t))
        self.assertEqual([(x, s + 1, b"\x59" if s & 0xF0 == 0xC0 and d == b"\x5a" else d) for x, s, d in a[0]], b[0])
        self.assertEqual(a[1:], b[1:])
        with self.assertRaises(ValueError):
            pr.up_a_channel(made_up(random.Random(3), (9,)))

    def test_excerpt(self):
        rng = random.Random(4)
        for _ in range(50):
            t = made_up(rng)
            evs, length, _end = pr.events(t)
            at, secs = rng.uniform(5, 60), rng.uniform(1, 20)
            a, b = round(at * pr.TICKS), round((at + secs) * pr.TICKS)
            cut, cut_length, _end = pr.events(pr.excerpt(t, at, secs))
            self.assertEqual(cut_length, b - a)

            def state(e, upto):              # programs and controllers by then
                s = {}
                for x, st, d in e:
                    if x < upto and st & 0xF0 in (0xB0, 0xC0):
                        s[st, d[0] if st & 0xF0 == 0xB0 else 0] = d
                return s
            self.assertEqual(state(evs, b), state(cut, b - a))
            starts = [(x - a, st, d) for x, st, d in evs if a <= x < b and st & 0xF0 == 0x90]
            self.assertEqual(starts, [e for e in cut if e[1] & 0xF0 == 0x90])
            on = set()                       # no note ends that didn't start
            for _x, st, d in cut:
                if st & 0xF0 == 0x90:
                    on.add((st & 15, d[0]))
                elif st & 0xF0 == 0x80:
                    self.assertIn((st & 15, d[0]), on)


if __name__ == "__main__":
    unittest.main()
