#!/usr/bin/env python3
"""SPUTM-CoCo 8x8 font builder (milestone M4).

    mkfont.py font8x8_basic.h > src/platform/coco3/font_data.asm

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


def main():
    src = open(sys.argv[1]).read()
    rows = re.findall(r"\{\s*((?:0x[0-9A-Fa-f]{2},?\s*){8})\}", src)
    glyphs = [[reverse(int(v, 16)) for v in re.findall(r"0x[0-9A-Fa-f]{2}", r)] for r in rows]
    assert len(glyphs) == 128, len(glyphs)
    glyphs[0x60] = glyphs[0x22]
    glyphs[0x40] = [0] * 8
    for code, g in {**BOX, **ARROWS}.items():
        glyphs[code] = g
    print("; SPUTM-CoCo 8x8 font, made by tools/coco3/mkfont.py; do not edit.")
    print("; ASCII glyphs: font8x8 by Daniel Hepper, public domain.")
    print("        SECTION rodata")
    print("_font_data      EXPORT")
    print("_font_data")
    for i, g in enumerate(glyphs):
        print(f"        FCB     {','.join(f'${b:02X}' for b in g)}   ; ${i:02X}")
    print("        ENDSECTION")


if __name__ == "__main__":
    main()
