#!/usr/bin/env python3
"""SPUTM-CoCo 8x8 font builder (milestone M4).

    mkfont.py font8x8_basic.h > src/platform/coco3/font_data.asm
    mkfont.py --chargen CHARGEN.ROM > build/coco3/font_cbm.asm

With --chargen, the glyphs come instead from a Commodore character ROM
you supply (a C64 character ROM, 4K: its second half is the upper and
lower case set; or any file whose 2K at --offset holds that set), laid out
as MEGASPUTM's charset.c lays out the MEGA65's ROM font: the same set, the
lower case letters moved to $61-$7A, the quotation mark at $60 and the box
symbols at $0D-$10, $1A, $1B. The ROM is Commodore's and stays out of the
repository, like the game data (Makefile: CHARGEN=path).

Either way, MEGASPUTM's own redrawn characters from src/charset.c go on
top (char_definitions: '@' blank, the ellipsis at '^', umlauts and others
at $5B-$5E and $7B-$7E, the inventory arrows at $FC-$FF).

ASCII glyphs come from Daniel Hepper's font8x8 (public domain, derived from
the public domain IBM VGA fonts; https://github.com/dhepper/font8x8). font8x8
stores the leftmost pixel in bit 0; the output has it in bit 7.

The table has 128 glyphs, 8 bytes each. The game's own codes are placed as
in MEGASPUTM's charset.c:
    $0D-$10 box corners (upper left, upper right, lower right, lower left)
    $1A, $1B box vertical and horizontal lines
    $40 '@' is blank: SCUMM v2 games pad text with it (Maniac Mansion's
            verbs, for one)
    $60 shows a quotation mark
    $FC-$FF inventory scroll arrows, stored at $1C-$1F (the text drawer maps
            codes $FC-$FF there)

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import re
import sys

ARROWS = {   # MEGASPUTM charset.c, codes $FC-$FF
    0x1C: [0x01, 0x03, 0x06, 0x0C, 0x18, 0x3E, 0x03, 0x00],
    0x1D: [0x80, 0xC0, 0x60, 0x30, 0x18, 0x7C, 0xC0, 0x00],
    0x1E: [0x00, 0x03, 0x3E, 0x18, 0x0C, 0x06, 0x03, 0x01],
    0x1F: [0x00, 0xC0, 0x7C, 0x18, 0x30, 0x60, 0xC0, 0x80],
}
BOX = {
    0x0D: [0x00, 0x00, 0x00, 0x1F, 0x18, 0x18, 0x18, 0x18],   # upper left
    0x0E: [0x00, 0x00, 0x00, 0xF8, 0x18, 0x18, 0x18, 0x18],   # upper right
    0x0F: [0x18, 0x18, 0x18, 0xF8, 0x00, 0x00, 0x00, 0x00],   # lower right
    0x10: [0x18, 0x18, 0x18, 0x1F, 0x00, 0x00, 0x00, 0x00],   # lower left
    0x1A: [0x18] * 8,                                          # vertical
    0x1B: [0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x00],   # horizontal
}


def reverse(b):
    return int(f"{b:08b}"[::-1], 2)


def upstream_chars():
    """{code: 8 rows} from MEGASPUTM's charset.c char_definitions."""
    import os
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "src", "charset.c")
    s = open(path).read()
    a = s.index("char_definitions[][9] = {")
    body = s[a:s.index("};", a)]
    out = {}
    for e in re.findall(r"\{([^{}]*)\}", body):
        v = [int(x, 0) for x in re.findall(r"0[xb][0-9a-fA-F]+|\b\d+\b", e)]
        out[v[0]] = v[1:9]
    return out


def from_chargen(path, offset):
    rom = open(path, "rb").read()
    cset = rom[offset:offset + 0x800]
    assert len(cset) == 0x800, "no 2K character set at that offset"
    cbm = [list(cset[i * 8:i * 8 + 8]) for i in range(256)]
    glyphs = [g[:] for g in cbm[:128]]
    for i in range(26):                 # lower case letters to $61-$7A
        glyphs[0x61 + i] = cbm[0x01 + i]
    glyphs[0x60] = cbm[0x22]            # quotation mark
    for src, dst in ((0x70, 0x0D), (0x6E, 0x0E), (0x7D, 0x0F), (0x6D, 0x10),
                     (0x5D, 0x1A), (0x40, 0x1B)):
        glyphs[dst] = cbm[src]          # box symbols
    return glyphs


def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("font8x8", nargs="?")
    ap.add_argument("--chargen", help="a Commodore character ROM (yours: not in the repository)")
    ap.add_argument("--offset", type=lambda x: int(x, 0), default=0x800,
                    help="where its upper/lower case set starts (default $800, a C64 ROM)")
    args = ap.parse_args()
    if args.chargen:
        glyphs = from_chargen(args.chargen, args.offset)
        source = "a Commodore character ROM supplied at build time"
    else:
        src = open(args.font8x8).read()
        rows = re.findall(r"\{\s*((?:0x[0-9A-Fa-f]{2},?\s*){8})\}", src)
        glyphs = [[reverse(int(v, 16)) for v in re.findall(r"0x[0-9A-Fa-f]{2}", r)] for r in rows]
        assert len(glyphs) == 128, len(glyphs)
        glyphs[0x60] = glyphs[0x22]
        for code, g in BOX.items():
            glyphs[code] = g
        source = "font8x8 by Daniel Hepper, public domain"
    glyphs[0x40] = [0] * 8
    for code, g in ARROWS.items():
        glyphs[code] = g
    for code, g in upstream_chars().items():   # MEGASPUTM's own characters
        if code < 0x80 and code not in (0x00,):
            glyphs[code] = g
        elif code >= 0xFC:
            glyphs[code - 0xE0] = g     # $FC-$FF are drawn from $1C-$1F
    print("; SPUTM-CoCo 8x8 font, made by tools/coco3/mkfont.py; do not edit.")
    print(f"; ASCII glyphs: {source}; special characters: MEGASPUTM's charset.c.")
    print("        SECTION rodata")
    print("_font_data      EXPORT")
    print("_font_data")
    for i, g in enumerate(glyphs):
        print(f"        FCB     {','.join(f'${b:02X}' for b in g)}   ; ${i:02X}")
    print("        ENDSECTION")


if __name__ == "__main__":
    main()
