#!/usr/bin/env python3
"""The game's own fonts for the CoCo: SCUMM v4's 901.LFL to 904.LFL or v3's
99.LFL, packed for v3_font.asm.

    mkcharset.py GAMEDIR OUT.BIN --at OFFSET [--max SIZE] [--first N:C ...]
    mkcharset.py GAMEDIR --png SHEET.PNG       look at them

A glyph is kept as its letter only, a bit a pixel. The black outline of the
two-colour fonts isn't kept: it is the letter's neighbours, and the drawing
works it out (a few letters gain a corner pixel by that). A glyph that has no
outline where it should (Loom's staff notes) says so.

Out, to be put OFFSET bytes into its block, which is seen at $C000:
    5 words    where each charset (0-4) is (one that isn't there: the usual one)
  a charset
    height, flags (1: outlined), first character, how many
    a word for each: where its glyph is, 0 for none
  a glyph
    how far on the next one goes
    bits 0-4: the letter's first column + 4, 6: no outline, 7: two bytes a row
    its first row << 4 | its rows
    the rows, from the left

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import argparse
import os
import struct
import sys

WINDOW = 0xC000
HEADER = 21                     # size, 2 bytes, 15 colours


def charset(path):
    """(bits a pixel, height, {character: (width, x, y, rows of pixels)})"""
    with open(path, "rb") as f:
        b = f.read()
    bits, height, count = b[HEADER], b[HEADER + 1], struct.unpack_from("<H", b, HEADER + 2)[0]
    glyphs = {}
    for c in range(count):
        at = struct.unpack_from("<I", b, HEADER + 4 + c * 4)[0]
        if not at:
            continue
        at += HEADER
        w, h, dx, dy = struct.unpack_from("<BBbb", b, at)
        bit = (at + 4) * 8
        rows = []
        for _y in range(h):
            row = []
            for _x in range(w):
                v = 0
                for _ in range(bits):
                    v = v * 2 + (b[bit >> 3] >> (7 - (bit & 7)) & 1)
                    bit += 1
                row.append(v)
            rows.append(row)
        glyphs[c] = (w, dx, dy, rows)
    return bits, height, glyphs


def old_charset(path):
    """The same of a v3 game's font (99.LFL): letters of 8 rows and up to 8
    columns, one bit a pixel, after a table of their widths. Its "@" isn't
    printed."""
    with open(path, "rb") as f:
        b = f.read()
    count, height = b[6], b[7]              # (after its size and 4 bytes)
    if len(b) < 8 + 9 * count:
        raise ValueError(f"{path}: not a v3 font")
    widths, bits = b[8:8 + count], b[8 + count:]
    return 1, height, {c: (widths[c], 0, 0,
                           [[bits[8 * c + y] >> 7 - x & 1 for x in range(8)] for y in range(8)])
                       for c in range(count) if c != 64 and widths[c]}


def pack_glyph(glyph, outlined):
    w, dx, dy, rows = glyph
    ink = [(x, y) for y, row in enumerate(rows) for x, v in enumerate(row) if v == 1]
    if not ink:
        return bytes((w + dx, 4, 0))
    x0, x1 = min(x for x, _ in ink), max(x for x, _ in ink)
    y0, y1 = min(y for _, y in ink), max(y for _, y in ink)
    wide = x1 - x0 >= 8
    bare = outlined and not any(v == 2 for row in rows for v in row)
    left = x0 + dx + 4
    if not 0 <= left < 32 or y0 + dy > 15 or y1 - y0 > 14 or x1 - x0 > 15:
        raise ValueError("glyph too large")
    out = bytearray((w + dx, left | bare << 6 | wide << 7, y0 + dy << 4 | y1 - y0 + 1))
    for y in range(y0, y1 + 1):
        v = sum(0x8000 >> x - x0 for x in range(x0, x1 + 1) if rows[y][x] == 1)
        out += struct.pack(">H", v) if wide else bytes((v >> 8,))
    return bytes(out)


def pack(sets, at, limits, accents, apart=None, drop=()):
    """The block's bytes from offset `at`, and those of charset apart[0], if it
    is to go into another block from offset apart[1]."""
    first_out = out = bytearray(10)
    other = bytearray()
    first_at, shared = at, {}
    for number, (bits, height, glyphs) in sorted(sets.items()):
        out, at = (other, apart[1]) if apart and number == apart[0] else (first_out, first_at)
        low, high = limits.get(number, (0, 255))
        high_ones = {accents[number][c]: g for c, g in glyphs.items()
                     if c in accents.get(number, ())}
        glyphs = {c: g for c, g in glyphs.items() if low <= c <= high and c not in drop}
        if high_ones.keys() & glyphs.keys():
            raise ValueError("an accented letter's place is taken")
        glyphs.update(high_ones)
        first, last = min(glyphs), max(glyphs)
        struct.pack_into(">H", first_out, number * 2, WINDOW + at + len(out))
        out += bytes((height, bits == 2, first, last - first + 1))
        table = len(out)
        out += bytes(2 * (last - first + 1))
        same = shared.setdefault(id(out), {})    # (alike in any of the block's charsets)
        for c, g in sorted(glyphs.items()):
            data = pack_glyph(g, bits == 2)
            if data not in same:
                same[data] = WINDOW + at + len(out)
                out += data
            struct.pack_into(">H", out, table + 2 * (c - first), same[data])
    out = first_out
    usual = 2 if 2 in sets else min(sets)   # for one that isn't there
    for number in range(5):
        if number not in sets:
            out[2 * number:2 * number + 2] = out[2 * usual:2 * usual + 2]
    return bytes(out), bytes(other)


def sheet(sets, path):
    from PIL import Image, ImageDraw
    image = Image.new("RGB", (1000, 700), (90, 90, 160))
    draw, y = ImageDraw.Draw(image), 6
    for _n, (_bits, height, glyphs) in sorted(sets.items()):
        x = 6
        for _c, (w, _dx, dy, rows) in sorted(glyphs.items()):
            if x + 3 * w > 990:
                x, y = 6, y + 3 * height + 9
            for j, row in enumerate(rows):
                for i, v in enumerate(row):
                    if v:
                        draw.rectangle((x + 3 * i, y + 3 * (j + dy), x + 3 * i + 2,
                                        y + 3 * (j + dy) + 2), fill=(255,) * 3 if v == 1 else 0)
            x += 3 * w + 6
        y += 3 * height + 24
    image.save(path)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("gamedir")
    ap.add_argument("out", nargs="?")
    ap.add_argument("--at", type=lambda s: int(s, 0), default=0)
    ap.add_argument("--max", type=lambda s: int(s, 0), default=0x2000)
    ap.add_argument("--first", action="append", default=[], metavar="N:LOW-HIGH",
                    help="only these characters of charset N")
    ap.add_argument("--accent", action="append", default=[], metavar="N:C=D,C=D",
                    help="and character C, put at code D")
    ap.add_argument("--drop", default="", metavar="C,C", help="leave these characters out")
    ap.add_argument("--apart", metavar="N:OFFSET:OUT.BIN",
                    help="charset N goes into another block, from OFFSET to its end")
    ap.add_argument("--png")
    a = ap.parse_args()
    names = {n.lower(): os.path.join(a.gamedir, n) for n in os.listdir(a.gamedir)}
    sets = {n: charset(names[f"90{n}.lfl"]) for n in range(1, 5) if f"90{n}.lfl" in names}
    if not sets:                            # v3: 99.LFL is charset 0, 98.LFL charset 1
        sets = {n: old_charset(names[f"{99 - n}.lfl"]) for n in (0, 1) if f"{99 - n}.lfl" in names}
    if not sets:
        sys.exit(f"{a.gamedir} has neither 901.LFL to 904.LFL nor 99.LFL (the game's fonts)")
    if a.png:
        sheet(sets, a.png)
    if a.out:
        limits = {}
        for text in a.first:
            n, _, span = text.partition(":")
            limits[int(n)] = tuple(int(v) for v in span.split("-"))
        accents = {int(t.partition(":")[0]): {int(c): int(d) for c, _, d in (
                       v.partition("=") for v in t.partition(":")[2].split(","))}
                   for t in a.accent}
        apart = None
        if a.apart:
            n, offset, apart_out = a.apart.split(":", 2)
            apart = int(n), int(offset, 0)
        data, other = pack(sets, a.at, limits, accents, apart,
                           {int(c) for c in a.drop.split(",") if c})
        if apart:
            if apart[1] + len(other) > 0x2000:
                sys.exit(f"charset {apart[0]} takes {len(other)} bytes: too many")
            with open(apart_out, "wb") as f:
                f.write(other)
        if a.at + len(data) > a.max:
            sys.exit(f"the fonts take {len(data)} bytes, {a.at + len(data) - a.max} too many")
        with open(a.out, "wb") as f:
            f.write(bytes(a.at) + data)
        print(f"fonts {', '.join(str(900 + n) for n in sets)}: {len(data)} bytes, "
              f"{a.max - a.at - len(data)} free")
    return 0


if __name__ == "__main__":
    sys.exit(main())
