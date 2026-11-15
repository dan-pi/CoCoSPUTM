#!/usr/bin/env python3
"""SPUTM-CoCo - SCUMM v3 (EGA) pictures in the CoCo engine's own picture form.

The v3 games store a picture as 8-pixel strips, each its own column-major
run stream (v3data.decode_strip_ega; runs of one colour, of two alternating,
or the column to the left again). The engine's decoder (room_asm.asm
room_decode, reference roomgfx.decode_rle) reads a SCUMM v2 picture: ONE
stream of columns, a run carrying over from column to column:
    byte b: bit 7 set   -> run of (b & 0x7f) pixels copied from the column
                           to the left (same row)
            bit 7 clear -> run of (b >> 4, 1-7) pixels of colour (b & 15)
            a run length of 0 means the next byte holds it (0 there: 256)
One opcode is added for v3 pictures, which dither a lot (alternating pairs
of colours): $FF, two colours (high nibble first), a length (0: 256), the
phase carrying from column to column; copy runs therefore stop at 126.
room_asm.asm decodes it when built for SCUMM_V3. The height is the call's
(144 rows for a v3 room), not the format's.

    v3gfx.py GAMEDIR --layout     the rooms that are not 128 rows high, whether
                                  each scrolls, and how each is handled (below)
    v3gfx.py GAMEDIR              every room's and object's picture: size in
                                  the original and as converted, and a check
                                  that decoding the conversion gives the
                                  same pixels

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import sys
import os
import re

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v3data
import roomgfx

# The engine's room view is ROOM_ROWS (128) rows, shown at screen rows 16..143.
# ScummVM (Gdi/initScreens) draws a room's picture from picture row 0 at the
# top of the "main" screen, for as many rows as the game's roomOps
# screen(top, bottom) asks, and shows nothing else of it:
#   Loom   screen(0, 144) always: picture rows 0..143 at screen rows 0..143,
#          dialog over the top. The engine's 128 rows are picture rows 16..143
#          and rows 0..15 are the EXTRA BAND, shown under the dialog line.
#   Indy 3 screen(16, 144) in play: picture rows 0..127 at screen rows 16..143
#          - exactly the engine's view. Some rooms are taller (136..200 rows)
#          and are shown in full only when a script switches to a tall screen
#          (0|8|16, 200 and the like: close-ups and cutscenes, verbs hidden):
#          the rows from 128 down are then the EXTRA BAND, at screen rows 144..
# How a room is handled depends on whether it scrolls (wider than 320):
#   fit   128 rows: as the v2 engine has it
#   band  does not scroll: the band is a fixed picture, stored apart from the
#         room's picture; the engine draws it in a second pass (Loom after
#         each redraw and once dialog text has been cleared; Indy 3 only
#         while a tall screen is active)
#   crop  scrolls: only the 128 rows are kept (for now: a band that scrolls
#         with the camera is a later job)
ROOM_ROWS = 128
SCREEN_W = 320
LOOM_CORE_FIRST = 16                # Loom: the picture rows above are the band


def game_of(g):
    """'loom' (every room 144 rows) or 'indy3'."""
    for rid in range(len(g.index["room"])):
        hd = g.room_header(rid)
        if hd and hd["height"] == ROOM_ROWS:
            return "indy3"
    return "loom"


def room_layout(game, width, height):
    """How a room of this size is handled: a dict with kind (fit, band,
    crop), the picture rows kept in the 128 (core_first, core_rows: fewer
    than 128 when the room ends sooner, the rest left blank), and the band's
    rows (top, bottom: picture row ranges, empty for fit and crop)."""
    scrolls = width > SCREEN_W
    first = LOOM_CORE_FIRST if game == "loom" else 0
    if height <= ROOM_ROWS:
        return dict(kind="fit", scrolls=scrolls, core_first=0, core_rows=height,
                    top=(0, 0), bottom=(0, 0))
    core_rows = min(ROOM_ROWS, height - first)
    end = first + core_rows
    top = (0, first)
    bottom = (end, height) if height > end else (0, 0)
    if scrolls:
        return dict(kind="crop", scrolls=True, core_first=first,
                    core_rows=core_rows, top=(0, 0), bottom=(0, 0))
    return dict(kind="band", scrolls=False, core_first=first,
                core_rows=core_rows, top=top, bottom=bottom)


def split_picture(game, rows):
    """A room's picture [height][width] -> (core, top, bottom): the 128 rows
    the engine draws (padded with colour 0), and the two band pictures (empty
    lists when there is no band)."""
    h, w = len(rows), len(rows[0])
    lay = room_layout(game, w, h)
    core = rows[lay["core_first"]:lay["core_first"] + lay["core_rows"]]
    core = core + [[0] * w for _ in range(ROOM_ROWS - len(core))]
    t0, t1 = lay["top"]
    b0, b1 = lay["bottom"]
    return core, rows[t0:t1], rows[b0:b1]


# roomOps (0x33 and its variable forms) with direct word parameters and
# sub-op 3: the screen(top, bottom) calls the games make
_SCREEN = re.compile(rb"[\x33\x73]([\x00-\x40])\x00([\x80-\xc8])\x00\x03")


def screen_modes(g):
    """{room: {(top, bottom), ...}}: the screen(top, bottom) calls found in
    each room's own scripts (a byte-pattern scan)."""
    out = {}
    for rid in range(len(g.index["room"])):
        r = g.resource("room", rid)
        if r:
            m = {(x.group(1)[0], x.group(2)[0]) for x in _SCREEN.finditer(r)}
            if m:
                out[rid] = m
    return out


def layout_table(g):
    """[(room, width, height, layout)] for every room that is not 128 rows."""
    game = game_of(g)
    out = []
    for rid in range(len(g.index["room"])):
        hd = g.room_header(rid)
        if hd and hd["height"] != ROOM_ROWS:
            out.append((rid, hd["width"], hd["height"],
                        room_layout(game, hd["width"], hd["height"])))
    return out


def print_layout(g):
    tab = layout_table(g)
    modes = screen_modes(g)
    print("game:", game_of(g))
    n = {"band": 0, "crop": 0}
    print("room  size      kind  core rows   top band  bottom band  screen(top,bottom) calls")
    for rid, w, h, lay in tab:
        n[lay["kind"]] += 1
        t0, t1 = lay["top"]
        b0, b1 = lay["bottom"]
        print(f"{rid:4d}  {w:4d}x{h:<4d} {lay['kind']:5s} "
              f"{lay['core_first']:2d}+{lay['core_rows']:<3d}    "
              f"{(t1 - t0):3d} rows  {(b1 - b0):3d} rows   "
              f"{sorted(modes.get(rid, ()))}")
    print(f"{len(tab)} rooms not 128 rows: {n['band']} band (fixed second pass), "
          f"{n['crop']} crop (scrolling)")


def to_columns(rows):
    """[height][width] -> columns[x][y]"""
    h, w = len(rows), len(rows[0])
    return [[rows[y][x] for y in range(h)] for x in range(w)]


def encode(rows):
    """A picture ([height][width] colours) as the engine's run stream: at
    each point the run that covers the most pixels a byte of 'the left
    column again' (at most 126 long: $FF is the dither escape), 'one colour'
    or 'two colours alternating' ($FF, the pair, a length); a run crossing
    columns."""
    cols = to_columns(rows)
    h = len(rows)
    flat = [v for c in cols for v in c]                   # column-major
    n = len(flat)
    out = bytearray()
    i = 0
    while i < n:
        c = flat[i]
        j = i
        while j < n and flat[j] == c and j - i < 255:
            j += 1
        same = j - i
        k = i
        while k < n and flat[k] == (flat[k - h] if k >= h else 0) and k - i < 255:
            k += 1
        copy = k - i
        alt = 0
        if i + 1 < n and flat[i + 1] != c:
            alt = 2
            while i + alt < n and flat[i + alt] == flat[i + (alt & 1)] and alt < 255:
                alt += 1
        cost_same = 1 if same <= 7 else 2
        cost_copy = 1 if copy <= 126 else 2
        score = [(same / cost_same, 's'), (copy / cost_copy if copy else 0, 'c'),
                 (alt / 3 if alt >= 4 else 0, 'a')]
        best = max(score)[1]
        if best == 'a':
            out += bytes([0xFF, flat[i] << 4 | flat[i + 1], alt])
            i += alt
        elif best == 'c':
            if copy <= 126:
                out.append(0x80 | copy)
            else:
                out += bytes([0x80, copy])
            i += copy
        else:
            if same <= 7:
                out.append(same << 4 | c)
            else:
                out += bytes([c, same])
            i += same
    return bytes(out)



def encode_room_strips(rows):
    """Encode each 8-pixel room strip as a self-contained decoder stream.

    A new stream resets both the previous-column buffer and run state. The
    returned tuple holds a byte blob and its strip offsets, including a final
    end offset. Offsets are relative to the blob and may exceed 64 KiB; this
    is an in-memory conversion API, not yet an on-disk resource format.
    """
    if not rows or not rows[0]:
        raise ValueError("room picture must be non-empty")
    width = len(rows[0])
    if width % 8 or any(len(row) != width for row in rows):
        raise ValueError("room picture must be rectangular and strip aligned")
    blob = bytearray()
    offsets = [0]
    for x in range(0, width, 8):
        blob.extend(encode([row[x:x + 8] for row in rows]))
        offsets.append(len(blob))
    return bytes(blob), offsets


def check_room_strips(rows, blob, offsets):
    """Check that every independently addressable stream round-trips."""
    width = len(rows[0])
    if len(offsets) != width // 8 + 1 or offsets[0] != 0 or offsets[-1] != len(blob):
        return False
    for strip in range(width // 8):
        start, end = offsets[strip:strip + 2]
        if start >= end:
            return False
        section = [row[strip * 8:strip * 8 + 8] for row in rows]
        if not check(section, blob[start:end]):
            return False
    return True

def check(rows, data):
    h, w = len(rows), len(rows[0])
    cols, end = roomgfx.decode_rle(data + bytes(16), 0, w, h, dither=True)
    return cols == to_columns(rows) and end <= len(data)


def main():
    g = v3data.V3Game(sys.argv[1])
    if "--layout" in sys.argv[2:]:
        print_layout(g)
        return
    tot_orig = tot_new = n_pics = bad = 0
    rooms = [i for i in range(len(g.index["room"])) if g.room_header(i)]
    for rid in rooms:
        r = g.resource("room", rid)
        pics = [("room", v3data.room_image(g, rid))]
        for ob in v3data.room_objects(g, rid):
            im = v3data.object_image(g, rid, ob)
            if im:
                pics.append((f"obj {ob['number']}", im))
        import struct
        orig = struct.unpack_from("<H", r, struct.unpack_from("<H", r, 0x0A)[0])[0]
        new_room = 0
        for name, rows in pics:
            data = encode(rows)
            n_pics += 1
            if not check(rows, data):
                bad += 1
                print(f"room {rid} {name}: MISMATCH")
            if name == "room":
                new_room = len(data)
            tot_new += len(data)
        tot_orig += orig
        print(f"room {rid:2d} {len(rows[0]) if False else ''}picture {orig:6,} -> {new_room:6,} bytes, {len(pics) - 1} object pictures")
    print(f"{n_pics} pictures, {bad} mismatches; room pictures {tot_orig:,} originally, "
          f"all pictures {tot_new:,} converted")


if __name__ == "__main__":
    main()

