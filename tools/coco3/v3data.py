#!/usr/bin/env python3
"""SPUTM-CoCo (branch coco3-v3) - read a SCUMM v3 "old bundle" game (Loom,
Indiana Jones and the Last Crusade; EGA, and their demos)

The files are XOR $FF like v2's. 00.LFL: magic u16 ($0100), global
object count u16, 4 bytes per object, then rooms, costumes, scripts and
sounds: a count byte, one room byte per entry, one u16 offset per entry.
A room file NN.LFL holds the room resource at offset 0 and the others at
their index offsets, each starting with a u16 size (then 2 bytes), as v2.

  python3 v3data.py GAMEDIR [PNGDIR]      (an inventory; rooms as PNGs)
  python3 v3data.py GAMEDIR --scripts DIR (each script as descumm -3 reads it:
                                          global, room and object verb scripts)

A script's code starts 4 bytes in (after the size u16 and 2 bytes);
--scripts wraps it in the 6-byte header descumm (scummvm-tools) expects.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import os
import struct
import sys

KINDS = ("room", "costume", "script", "sound")


class V3Game:
    def __init__(self, path):
        self.path = path
        self.files = {}
        d = self.lfl(0)
        self.magic, n = struct.unpack_from("<HH", d, 0)
        self.objects = [d[4 + 4 * k:8 + 4 * k] for k in range(n)]
        p = 4 + 4 * n
        self.index = {}
        for kind in KINDS:
            c = d[p]
            p += 1
            rooms = list(d[p:p + c])
            p += c
            offs = list(struct.unpack_from(f"<{c}H", d, p))
            p += 2 * c
            self.index[kind] = list(zip(rooms, offs))
        if p != len(d):
            raise ValueError(f"index: {len(d)} bytes, tables end at {p}")

    def lfl(self, n):
        if n not in self.files:
            fn = os.path.join(self.path, f"{n:02d}.LFL")
            with open(fn, "rb") as f:
                self.files[n] = bytes(b ^ 0xFF for b in f.read())
        return self.files[n]

    def has_room(self, n):
        return os.path.exists(os.path.join(self.path, f"{n:02d}.LFL"))

    def starts(self, room):
        """Where resources start in a room file: they follow one another,
        each led by its u16 size (an index entry elsewhere is stray)."""
        f = self.lfl(room)
        out, p = set(), 0
        while p + 4 <= len(f):
            size = struct.unpack_from("<H", f, p)[0]
            if size < 4:
                break
            out.add(p)
            p += size
        return out

    def resource(self, kind, rid):
        """The resource's bytes (its size u16 first), or None."""
        room, off = self.index[kind][rid]
        if kind == "room":
            room = rid                   # (its own file; the byte is the disk)
        if room in (0, 255) or not self.has_room(room):
            return None
        f = self.lfl(room)
        if kind == "room":
            off = 0
        if off + 4 > len(f) or off not in self.starts(room):
            return None
        size = struct.unpack_from("<H", f, off)[0]
        if size < 4 or off + size > len(f):
            return None
        return f[off:off + size]

    def room_header(self, rid):
        r = self.resource("room", rid)
        if r is None:
            return None
        w, h = struct.unpack_from("<HH", r, 4)
        return {"size": len(r), "width": w, "height": h}


EGA = [(0, 0, 0), (0, 0, 170), (0, 170, 0), (0, 170, 170), (170, 0, 0), (170, 0, 170),
       (170, 85, 0), (170, 170, 170), (85, 85, 85), (85, 85, 255), (85, 255, 85),
       (85, 255, 255), (255, 85, 85), (255, 85, 255), (255, 255, 85), (255, 255, 255)]


def decode_strip_ega(src, p, height):
    """One 8-pixel strip (ScummVM Gdi::drawStripEGA): runs down each
    column, column after column. Returns [height][8] colour indices."""
    out = [[0] * 8 for _ in range(height)]
    x = y = 0

    def put(c):
        nonlocal x, y
        out[y][x] = c
        y += 1
        if y >= height:
            y = 0
            x += 1
    while x < 8:
        c = src[p]
        p += 1
        if c & 0x80:
            run = c & 0x3F
            if c & 0x40:                     # two colours, alternating
                c2 = src[p]
                p += 1
                if run == 0:
                    run = src[p]
                    p += 1
                for z in range(run):
                    if x < 8:
                        put(c2 & 15 if z & 1 else c2 >> 4)
            else:                            # the column to the left again
                if run == 0:
                    run = src[p]
                    p += 1
                for _ in range(run):
                    if x < 8:
                        put(out[y][x - 1] if x else 0)
        else:
            run = c >> 4
            if run == 0:
                run = src[p]
                p += 1
            for _ in range(run):
                if x < 8:
                    put(c & 15)
    return out


def room_image(g, rid):
    """The room's picture: [height][width] colour indices. Image at the
    room's offset $0A: a u16 length, then a u16 offset per strip (from the
    image's start)."""
    r = g.resource("room", rid)
    w, h = struct.unpack_from("<HH", r, 4)
    im = struct.unpack_from("<H", r, 0x0A)[0]
    rows = [[0] * w for _ in range(h)]
    for s in range(w // 8):
        off = struct.unpack_from("<H", r, im + 2 + 2 * s)[0]
        strip = decode_strip_ega(r, im + off, h)
        for y in range(h):
            rows[y][s * 8:s * 8 + 8] = strip[y]
    return rows


def decode_mask_strip(src, p, height):
    """One strip of a z-plane (ScummVM Gdi::decompressMaskImg): a byte (8
    pixels, bit 7 leftmost) per row; $80+n = n rows of the next byte,
    else n bytes as they are."""
    out = []
    while len(out) < height:
        b = src[p]
        p += 1
        if b & 0x80:
            out += [src[p]] * (b & 0x7F)
            p += 1
        else:
            out += list(src[p:p + b])
            p += b
    return out[:height]


def room_masks(g, rid, most=4):
    """The room's z-planes (1..), each [height][width] 0/1: plane 1 after
    the picture (the image's u16 length points past it), each next after
    the last; a u16 offset per strip (0: nothing in front there)."""
    r = g.resource("room", rid)
    w, h = struct.unpack_from("<HH", r, 4)
    im = struct.unpack_from("<H", r, 0x0A)[0]
    planes = []
    z = im + struct.unpack_from("<H", r, im)[0]
    while len(planes) < most and z + 2 * (w // 8) <= len(r):
        rows = [[0] * w for _ in range(h)]
        ok = True
        for s in range(w // 8):
            off = struct.unpack_from("<H", r, z + 2 * s)[0]
            if not off:
                continue
            if z + off >= len(r):
                ok = False
                break
            col = decode_mask_strip(r, z + off, h)
            for y in range(h):
                for b in range(8):
                    rows[y][s * 8 + b] = (col[y] >> (7 - b)) & 1
        if not ok:
            break
        planes.append(rows)
        break                       # (plane 1 only so far: where planes 2.. start is to check)
    return planes


def room_objects(g, rid):
    """The room's objects (ScummVM ScummEngine_v3old::resetRoomObjects and
    v4 resetRoomObject, old bundle): count at $14; from $1D a u16 image
    offset each, then a u16 code offset each. The code block (2 bytes
    before its offset) holds number u16 @6, x/8 @9, y/8 @10 (bit 7: parent
    state), width/8 @11, parent @12, height (bits 3-7) @17."""
    r = g.resource("room", rid)
    n = r[0x14]
    out = []
    for i in range(n):
        im, cd = struct.unpack_from("<HH", r, 0x1D + 2 * i)[0], struct.unpack_from("<H", r, 0x1D + 2 * (n + i))[0]
        c = cd - 2
        out.append({"number": struct.unpack_from("<H", r, c + 6)[0], "x": r[c + 9] * 8,
                    "y": (r[c + 10] & 0x7F) * 8, "width": r[c + 11] * 8, "parent": r[c + 12],
                    "height": r[c + 17] & 0xF8, "image": im, "code": cd})
    return out


def object_verbs(g, rid, ob):
    """An object's verb scripts (ScummVM getVerbEntrypoint, old bundle: the
    table 17 bytes into its code block, a verb byte and a u16 offset from
    the block's start each, ending at 0): {verb: code}. Each runs to the
    next verb's start, or to the end of the block (its size u16 at +0)."""
    r = g.resource("room", rid)
    o = ob["code"]
    if o + 18 > len(r):
        return {}
    end = min(len(r), o + struct.unpack_from("<H", r, o)[0])
    table, p = [], o + 17
    while p + 3 <= end and r[p]:
        table.append((r[p], o + struct.unpack_from("<H", r, p + 1)[0]))
        p += 3
    starts = sorted({a for _v, a in table if p <= a < end} | {end})
    out = {}
    for verb, at in table:
        if p <= at < end:
            stop = next(x for x in starts if x > at)
            out[verb] = r[at:stop]
    return out


def object_image(g, rid, ob):
    """An object's picture ([height][width]), strips as the room's (a u16
    length, a u16 offset per strip from the image's start), or None."""
    r = g.resource("room", rid)
    if not ob["image"] or not ob["width"] or not ob["height"]:
        return None
    w, h, im = ob["width"], ob["height"], ob["image"]
    first = struct.unpack_from("<H", r, im + 2)[0]
    if (first - 2) // 2 != w // 8:
        return None                     # (not this object's: a shared or no image)
    rows = [[0] * w for _ in range(h)]
    for s in range(w // 8):
        off = struct.unpack_from("<H", r, im + 2 + 2 * s)[0]
        strip = decode_strip_ega(r, im + off, h)
        for y in range(h):
            rows[y][s * 8:s * 8 + 8] = strip[y]
    return rows


def costume_pictures(g, cid, most=64):
    """A costume's pictures (ScummVM ClassicCostumeLoader, old bundle:
    offsets from the resource's start + 4... as _baseptr): the limbs'
    frame tables point at pictures, each width u16, height u16, rel x, rel
    y, move x, move y, then columns of runs (high nibble colour, low nibble
    count, 0: the next byte). Returns [(width, height, rows)], colour 0
    see-through."""
    r = g.resource("costume", cid)
    if r is None:
        return []
    base = -2 + 2                       # (_baseptr: ptr - 2, then + 2)
    ptr = -2
    fmt = r[ptr + 7] & 0x7F
    if fmt not in (0x58, 0x59):
        return []
    tab = ptr + 8 + 1                   # (no palette: a colour byte)
    frames = tab + 2
    seen, out = set(), []
    for limb in range(16):
        fo = struct.unpack_from("<H", r, frames + 2 * limb)[0]
        if not fo or base + fo + 2 > len(r):
            continue
        fp = base + fo
        for code in range(32):
            if fp + 2 * code + 2 > len(r):
                break
            po = struct.unpack_from("<H", r, fp + 2 * code)[0]
            pic = base + po
            if pic in seen or pic + 12 > len(r) or po == 0:
                continue
            w, h = struct.unpack_from("<HH", r, pic)
            if not (0 < w <= 160 and 0 < h <= 144):
                continue
            seen.add(pic)
            rows = [[0] * w for _ in range(h)]
            p, x, y = pic + 12, 0, 0
            while x < w and p < len(r):
                b = r[p]
                p += 1
                rep, col = b & 15, b >> 4
                if rep == 0:
                    rep = r[p]
                    p += 1
                for _ in range(rep):
                    if x < w:
                        rows[y][x] = col
                    y += 1
                    if y >= h:
                        y, x = 0, x + 1
            out.append((w, h, rows))
            if len(out) >= most:
                return out
    return out


def room_scripts(g, rid):
    """The room's own scripts (ScummVM room.cpp, v3): exit at the offset
    in $19, entry at $1B, local scripts from 29 + objects * 4 + sounds +
    scripts: (id, u16 offset) until 0. Each runs to the next one (or an
    object's code) begins. Returns {name: code}."""
    r = g.resource("room", rid)
    nobj, nsnd, nscr = r[20], r[23], r[24]
    found = {"exit": struct.unpack_from("<H", r, 0x19)[0], "entry": struct.unpack_from("<H", r, 0x1B)[0]}
    p = 29 + nobj * 4 + nsnd + nscr
    while r[p]:
        found[f"local{r[p]}"] = struct.unpack_from("<H", r, p + 1)[0]
        p += 3
    ends = sorted(set(v for v in found.values() if v) |
                  {struct.unpack_from("<H", r, 0x1D + 2 * (nobj + i))[0] - 2 for i in range(nobj)} |
                  {len(r)})
    out = {}
    for name, off in found.items():
        if off:
            end = min(e for e in ends if e > off)
            out[name] = r[off:end]
    return out


def write_png(path, rows, palette=EGA):
    import zlib
    h, w = len(rows), len(rows[0])
    raw = b"".join(b"\0" + bytes(v for c in row for v in palette[c]) for row in rows)

    def chunk(t, data):
        return struct.pack(">I", len(data)) + t + data + struct.pack(">I", zlib.crc32(t + data) & 0xFFFFFFFF)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def main():
    g = V3Game(sys.argv[1])
    print(f"magic {g.magic:#06x}, {len(g.objects)} objects")
    for kind in KINDS:
        got = [i for i in range(len(g.index[kind])) if g.resource(kind, i)]
        size = sum(len(g.resource(kind, i)) for i in got)
        print(f"{kind:8s} {len(g.index[kind]):4d} entries, {len(got):3d} present, {size:7,} bytes"
              + (f", largest {max(len(g.resource(kind, i)) for i in got):,}" if got else ""))
    rooms = [(i, g.room_header(i)) for i in range(len(g.index['room'])) if g.room_header(i)]
    print("rooms:", ", ".join(f"{i} {h['width']}x{h['height']}" for i, h in rooms))
    if len(sys.argv) > 3 and sys.argv[2] == "--scripts":
        os.makedirs(sys.argv[3], exist_ok=True)
        for rid, _h in rooms:
            for name, code in room_scripts(g, rid).items():
                with open(os.path.join(sys.argv[3], f"r{rid:02d}{name}.sc"), "wb") as f:
                    f.write(struct.pack("<I", len(code) + 6) + b"SC" + code)
            for ob in room_objects(g, rid):            # (3.3) the objects' verb scripts
                for verb, code in object_verbs(g, rid, ob).items():
                    with open(os.path.join(sys.argv[3], f"r{rid:02d}o{ob['number']:04d}v{verb:03d}.sc"), "wb") as f:
                        f.write(struct.pack("<I", len(code) + 6) + b"SC" + code)
        for i in range(len(g.index["script"])):
            r = g.resource("script", i)
            if r:
                with open(os.path.join(sys.argv[3], f"s{i:03d}.sc"), "wb") as f:
                    f.write(struct.pack("<I", len(r) - 4 + 6) + b"SC" + r[4:])
        return
    if len(sys.argv) > 2:                    # OUTDIR: each room's picture
        os.makedirs(sys.argv[2], exist_ok=True)
        for i, _h in rooms:
            write_png(os.path.join(sys.argv[2], f"room{i:02d}.png"), room_image(g, i))


if __name__ == "__main__":
    main()
