#!/usr/bin/env python3
"""SPUTM-CoCo room graphics reference (milestone M4).

Decodes a SCUMM v2 (Amiga) room file the way the CoCo 3 engine does, so the
6809 code can be checked against it:

    roomgfx.py ROOM.LFL OUT.png [--objects] [--mask] [--camera N]
    roomgfx.py --sums GAMEDATA         per-room checksums of the strip bitmap

Room header (little-endian): width at 4, height at 6, image at 10, mask at
12, object count at 20. Image: column-major RLE of 4-bit colours, a run
carries over from one column to the next:
    byte b: bit 7 set   -> run of (b & 0x7f) pixels copied from the column
                           to the left (same row)
            bit 7 clear -> run of (b >> 4) pixels of colour (b & 15)
            a run length of 0 means the next byte holds it (and a length
            byte of 0 means 256: the original's 8-bit counter wraps)
Mask: per 8-pixel column, 128 bytes (1 bit per pixel, bit 7 leftmost),
byte RLE: b & 0x80 -> next byte repeated (b & 0x7f) times, else b bytes.

The CoCo keeps a room as 8-pixel strips of 128 rows x 4 bytes (two pixels a
byte, left pixel in the high nibble), 16 strips to an 8K block.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import argparse
import os
import struct
import sys

HEIGHT = 128
STRIP_BYTES = HEIGHT * 4

# palette.h, 2-bit levels per channel
PALETTE = [(0, 0, 0), (0, 0, 2), (0, 2, 0), (0, 2, 2), (2, 0, 0), (2, 0, 2), (2, 1, 0), (2, 2, 2),
           (1, 1, 1), (1, 1, 3), (0, 3, 0), (0, 3, 3), (3, 1, 1), (3, 0, 3), (3, 3, 0), (3, 3, 3)]


PAD = 16384   # the CoCo zeroes memory after a room: images that overrun read zeros


class Room:
    def __init__(self, data):
        self.data = bytes(data) + bytes(PAD)
        self.width, self.height = struct.unpack_from("<HH", data, 4)
        self.image, self.mask_at = struct.unpack_from("<HH", data, 10)
        self.num_objects = data[20]

    def objects(self):
        """(x chars, y chars, width chars, height chars, image offset, id) per object.

        An image offset at or past the first object header is no image: the
        object is a hotspot drawn as part of the background (doors, Maniac
        Mansion has 171 of them). Its offset is reported as 0."""
        out = []
        n = self.num_objects
        headers = [self.data[28 + 2 * n + 2 * i] | self.data[29 + 2 * n + 2 * i] << 8 for i in range(n)]
        first_header = min(headers) if headers else 0
        for i in range(n):
            img = struct.unpack_from("<H", self.data, 28 + 2 * i)[0]
            hdr = struct.unpack_from("<H", self.data, 28 + 2 * n + 2 * i)[0]
            obj_id = struct.unpack_from("<H", self.data, hdr + 4)[0]
            x, y, w = self.data[hdr + 7], self.data[hdr + 8] & 0x1F, self.data[hdr + 9]
            h = self.data[hdr + 13] >> 3
            if img >= first_header:
                img = 0
            out.append((x, y, w, h, img, obj_id))
        return out


def decode_rle(data, pos, width, height, dither=False):
    """Columns of `height` colours, `width` of them. Returns (columns, end).
    dither (the v3 games' pictures, v3gfx.py): $FF is a run alternating two
    colours: $FF, the colours (high nibble first), a length (0: 256); the
    phase carries from column to column, and copy runs stop at 126."""
    cols, col = [], []
    left = [0] * height
    run, colour, keep, pair, phase = 0, 0, False, 0, 0
    while len(cols) < width:
        if run == 0:
            b = data[pos]
            pos += 1
            keep = bool(b & 0x80)
            if dither and b == 0xFF:
                pair = data[pos]
                run = data[pos + 1] or 256
                pos += 2
                phase = 0
                keep = 2
            elif keep:
                run = b & 0x7F
            else:
                run, colour = b >> 4, b & 15
            if run == 0:
                run = data[pos] or 256
                pos += 1
        run -= 1
        if keep == 2:
            col.append(pair & 15 if phase else pair >> 4)
            phase ^= 1
        else:
            col.append(left[len(col)] if keep else colour)
        if len(col) == height:
            cols.append(col)
            left = col
            col = []
    return cols, pos


def decode_mask(data, pos, width_chars):
    """Mask bytes, column-major: [char column][row]."""
    out = bytearray()
    total = width_chars * HEIGHT
    while len(out) < total:
        b = data[pos]
        pos += 1
        n = b & 0x7F
        if b & 0x80:
            out += bytes([data[pos]]) * n
            pos += 1
        else:
            out += data[pos:pos + n]
            pos += n
    return bytes(out[:total])


def render(room, objects=False):
    """Pixels as columns[x][y], with objects drawn on top if asked."""
    cols, _ = decode_rle(room.data, room.image, room.width, HEIGHT)
    if objects:
        for x, y, w, h, img, _id in room.objects():
            if not img or not w or not h:
                continue
            ocols, _ = decode_rle(room.data, img, w * 8, h * 8)
            for i, c in enumerate(ocols):
                X = x * 8 + i
                if X < room.width:
                    for j, v in enumerate(c):
                        if y * 8 + j < HEIGHT:
                            cols[X][y * 8 + j] = v
    return cols


def strips(cols):
    """The CoCo strip bitmap of a room."""
    out = bytearray()
    for s in range(len(cols) // 8):
        for y in range(HEIGHT):
            for p in range(0, 8, 2):
                out.append(cols[s * 8 + p][y] << 4 | cols[s * 8 + p + 1][y])
    return bytes(out)


def checksum(b):
    return sum(b) & 0xFFFF


def save_png(cols, path, mask=None, camera=None):
    from PIL import Image
    w = len(cols) if camera is None else 320
    x0 = 0 if camera is None else camera * 8
    img = Image.new("RGB", (w, HEIGHT))
    px = img.load()
    for x in range(w):
        for y in range(HEIGHT):
            if mask is not None:
                X = x0 + x
                on = mask[(X // 8) * HEIGHT + y] >> (7 - X % 8) & 1
                px[x, y] = (255, 255, 255) if on else (0, 0, 0)
            else:
                px[x, y] = tuple(v * 85 for v in PALETTE[cols[x0 + x][y]])
    img.save(path)


def room_files(gamedata):
    d = os.path.join(gamedata, "rooms")
    for name in sorted(os.listdir(d)):
        r = int(name[:2])
        if r:
            with open(os.path.join(d, name), "rb") as f:
                yield r, f.read()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("room")
    ap.add_argument("out", nargs="?")
    ap.add_argument("--objects", action="store_true")
    ap.add_argument("--mask", action="store_true")
    ap.add_argument("--camera", type=int)
    ap.add_argument("--sums", action="store_true", help="ROOM is a GAMEDATA folder: print checksums")
    a = ap.parse_args()
    if a.sums:
        for r, data in room_files(a.room):
            room = Room(data)
            plain = checksum(strips(render(room)))
            full = checksum(strips(render(room, True)))
            mask = checksum(decode_mask(data, room.mask_at, room.width // 8))
            print(f"{r:2d} {room.width:4d} {room.num_objects:3d} {plain:04x} {full:04x} {mask:04x}")
        return 0
    with open(a.room, "rb") as f:
        room = Room(f.read())
    cols = render(room, a.objects)
    mask = decode_mask(room.data, room.mask_at, room.width // 8) if a.mask else None
    save_png(cols, a.out, mask, a.camera)
    print(f"{room.width}x{room.height}, {room.num_objects} objects")
    return 0


if __name__ == "__main__":
    sys.exit(main())

