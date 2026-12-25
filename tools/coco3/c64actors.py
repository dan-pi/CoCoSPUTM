#!/usr/bin/env python3
"""SPUTM-CoCo - the C64 Zak McKracken's characters for the DOS game
(Zak and MM, Makefile C64DISKS).

They are drawn at half width, as the C64 draws them: a cel column is two
screen pixels (format byte $59; widths count columns, offsets pixels).

The game disks carry a C64 costume's own bytes; src/platform/coco3/
c64_costume.c rewrites it into the engine's costume format when it loads.
This chooses which costumes to take (the two versions number them alike),
and for each the three colours and the shift that put it where the DOS one
stands, both from the player's own files. convert() here is what the CoCo
does, byte for byte.

A disk entry: the C64 costume (its first word its length n), then 5 bytes -
the colours for pixel values 1-3, the shift x and y (signed) - then zeros (room
for the engine's costume and 256 bytes the CoCo works in).
The CoCo moves those n + 5 bytes to the entry's end and writes the engine's
costume from its start.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""
import collections
import struct

import c64data

LAST = 34               # Zak: costumes above this differ between the versions
# Maniac Mansion: the people. 19-22 (plant, flame, car, sparks) and 24 (which
# the C64 draws differently) stay the DOS version's.
SCRATCH = 256           # the CoCo's working bytes, in the entry
MM_TAKEN = tuple(range(1, 19)) + (23,)


def le(b, o):
    return b[o] | b[o + 1] << 8


def sb(v):
    return v - 256 if v > 127 else v


def rle(out, column, colours):
    """One pixel column (2-bit values) in the engine's RLE: colour in the
    high nibble, run in the low; 0 = the next byte is the run."""
    i = 0
    while i < len(column):
        j = i + 1
        while j < len(column) and column[j] == column[i] and j - i < 255:
            j += 1
        c = colours[column[i]] << 4
        if j - i < 16:
            out.append(c | (j - i))
        else:
            out += bytes((c, j - i))
        i = j


def cel(r, at, colours, shift):
    w, h = r[at], r[at + 1]
    out = bytearray(struct.pack(">HHhhhh", w * 4, h, sb(r[at + 2]) * 8 + shift[0],
                                -sb(r[at + 3]) + shift[1], sb(r[at + 4]) * 8, sb(r[at + 5])))
    p, left, again = at + 6, 0, False
    value = 0
    for _ in range(w):
        col = bytearray()
        for _ in range(h):
            if not left:
                k = r[p]
                p += 1
                left, again = k & 0x7F, bool(k & 0x80)
                if again:
                    value = r[p]
                    p += 1
            if not again:
                value = r[p]
                p += 1
            left -= 1
            col.append(value)
        for k in range(4):
            rle(out, [(v >> (6 - 2 * k)) & 3 for v in col], colours)
    return bytes(out)


def parts(r):
    """(animations, commands at, commands end, the 8 limb table offsets,
    where the cels begin); all offsets from r[4]."""
    n = le(r, 0)
    anims = r[4] + 1
    cmds = le(r, 6)
    tables = [le(r, 8 + 2 * i) for i in range(8)]
    ts = sorted(set(tables))
    first = n - 4
    for k, t in enumerate(ts):
        o = t
        end = ts[k + 1] if k + 1 < len(ts) else None
        while o < (end if end is not None else first) and 4 + o + 1 < n:
            c = le(r, 4 + o)
            if c and 4 + c + 6 <= n:
                first = min(first, c)
            o += 2
    if not (cmds <= ts[0] and ts[-1] <= first):
        raise ValueError("unexpected layout")
    return anims, cmds, ts[0], tables, first


def convert(entry_source, colours5):
    """The engine's costume (big-endian words) from a C64 one."""
    r = entry_source
    colours = [0] + list(colours5[:3])
    shift = (sb(colours5[3]), sb(colours5[4]))
    anims, cmds, cmds_end, tables, first = parts(r)
    out = bytearray(41 + 2 * anims)
    for i in range(anims):
        a = le(r, 24 + 2 * i)
        if not a:
            continue
        struct.pack_into(">H", out, 41 + 2 * i, len(out))
        p = 4 + a
        mask = r[p]
        p += 1
        out += bytes((mask, 0))
        for bit in range(8):
            if mask & (0x80 >> bit):
                j = r[p]
                p += 1
                out.append(j)
                if j != 0xFF:
                    out.append(r[p])
                    p += 1
    struct.pack_into(">H", out, 7, len(out))
    out += r[4 + cmds:4 + cmds_end]
    ts = sorted(set(tables))
    at, slots = {}, []
    for k, t in enumerate(ts):
        end = ts[k + 1] if k + 1 < len(ts) else first
        at[t] = len(out)
        for o in range(t, end, 2):
            slots.append((len(out), le(r, 4 + o)))
            out += bytes(2)
    done = {}
    for where, c in slots:
        if not c or 4 + c + 6 > le(r, 0):
            continue
        if c not in done:
            done[c] = len(out)
            out += cel(r, 4 + c, colours, shift)
        struct.pack_into(">H", out, where, done[c])
    for i in range(16):
        struct.pack_into(">H", out, 9 + 2 * i, at[tables[i & 7]])
    out[4] = anims - 1
    out[5] = 0x59
    out[6] = 1
    struct.pack_into(">H", out, 0, len(out))
    return bytes(out)


# ---- Maniac Mansion (SCUMM v0) ------------------------------------------------
# All offsets from r[9]. r[4] = n: the cels' offsets are r[9+2+i] (low) and
# r[9+n+i] (high), i < n - 2. r[5]: the frame table, r[7]: the commands, 8
# bytes (one a limb) for each chore and direction. A cel is 6 header bytes
# (width in 8-pixel cells, height, x, y, x move, y move), then its bytes.

HIDDEN = 0x7B           # the engine's "draw nothing for this limb"


def cel0(r, at, colours, shift):
    w, h = r[at], r[at + 1]
    out = bytearray(struct.pack(">HHhhhh", w * 4, h, sb(r[at + 2]) * 8 + shift[0],
                                -sb(r[at + 3]) + shift[1], sb(r[at + 4]) * 8, sb(r[at + 5])))
    for x in range(w):
        col = r[at + 6 + x:at + 6 + x + w * h:w]
        for k in range(4):
            rle(out, [(v >> (6 - 2 * k)) & 3 for v in col], colours)
    return bytes(out)


def convert0(r, colours5):
    """The engine's costume from a Maniac Mansion C64 one."""
    colours = [0] + list(colours5[:3])
    shift = (sb(colours5[3]), sb(colours5[4]))
    b = r[9:]
    n = r[4]
    frames, cmds = le(r, 5), le(r, 7)
    total = len(b) - cmds >> 3              # commands: 4 a chore
    cels = []
    for i in range(n - 2):
        o = b[2 + i] | b[n + i] << 8
        w, h = b[o], b[o + 1]
        cels.append(o if w and h and o + 6 + w * h <= len(b) else 0)

    def sequence(s):
        codes = []
        while b[frames + s + len(codes)] != 0xFF and len(codes) < 100:
            i = b[b[frames + s + len(codes)]]
            codes.append(i if i < len(cels) and cels[i] else HIDDEN)
        return codes

    def entry(cmd, limb):
        v = b[cmds + cmd * 8 + limb]
        return None if v == 0xFF else b[frames + b[frames + limb] + (v & 0x7F)]

    offset = {}
    for cmd in range(total):
        for limb in range(8):
            s = entry(cmd, limb)
            if s is not None:
                offset[s] = 0
    table = bytearray()
    for s in sorted(offset):
        q = sequence(s)
        offset[s] = len(table) if q else 0xFF
        table += bytes(q)
    anims = 24                              # chores 0-4, and talking (5)
    out = bytearray(41 + 2 * anims)
    for a in range(anims):
        if a < 20 and a >= total or a >= 20 and 16 + (a & 3) >= total:
            continue
        struct.pack_into(">H", out, 41 + 2 * a, len(out))
        mask_at = len(out)
        out += bytes(2)
        for limb in range(8):
            if a < 20:
                s = entry(a, limb)
                if s is None:
                    continue
                j = offset[s]
                out.append(j)
                if j != 0xFF:
                    out.append(len(sequence(s)) - 1)
            else:                           # talking: mouth open, then shut
                s, t = entry(12 + (a & 3), limb), entry(16 + (a & 3), limb)
                if s is None or t is None or offset[s] == 0xFF or offset[t] == 0xFF:
                    continue
                x, y = table[offset[s]], table[offset[t]]
                if x == y:
                    continue
                out += bytes((len(table), 3))
                table += bytes((x, x, y, y))
            out[mask_at] |= 0x80 >> limb
    if len(table) > 255:
        raise ValueError("command table too long")
    struct.pack_into(">H", out, 7, len(out))
    out += table
    level = len(out)
    out += bytes(2 * len(cels))
    for i, o in enumerate(cels):
        if o:
            struct.pack_into(">H", out, level + 2 * i, len(out))
            out += cel0(r, 9 + o, colours, shift)
    for i in range(16):
        struct.pack_into(">H", out, 9 + 2 * i, level)
    out[4] = anims - 1
    out[5] = 0x59
    out[6] = 1
    struct.pack_into(">H", out, 0, len(out))
    return bytes(out)


# ---- choosing colours and shift -----------------------------------------------

def standing(d, big):
    """{(x, y): colour} of an engine-format costume standing, facing south."""
    u = lambda o: struct.unpack_from(">H" if big else "<H", d, o)[0]
    state = {}
    for frame in (1, 2, 5):
        a = 2 + frame * 4
        if a > d[4] or not u(41 + 2 * a):
            continue
        o = u(41 + 2 * a)
        mask = u(o)
        o += 2
        for i in range(16):
            if mask & (0x8000 >> i):
                j = d[o]
                o += 1
                if j == 0xFF:
                    state.pop(i, None)
                else:
                    o += 1
                    state[i] = j
    img, xm, ym = {}, 0, 0
    for limb in sorted(state):
        code = d[u(7) + state[limb]] & 0x7F
        if code == 0x7B:
            continue
        c = u(u(9 + 2 * limb) + 2 * code)
        w, h, ox, oy, mx, my = struct.unpack_from(">HHhhhh" if big else "<HHhhhh", d, c)
        x0, y0 = xm + ox, ym + oy
        xm, ym = xm + mx, ym - my
        q, n = c + 12, 0
        while n < w * h:
            colour, run = d[q] >> 4, d[q] & 15
            q += 1
            if not run:
                run = d[q] or 256
                q += 1
            for _ in range(min(run, w * h - n)):
                if colour:
                    if d[5] & 1:                # half width
                        img[(x0 + 2 * (n // h), y0 + n % h)] = colour
                        img[(x0 + 2 * (n // h) + 1, y0 + n % h)] = colour
                    else:
                        img[(x0 + n // h, y0 + n % h)] = colour
                n += 1
    return img


def box(img):
    xs, ys = [x for x, _ in img], [y for _, y in img]
    return (min(xs) + max(xs)) // 2, max(ys)


def params(r, dos, make=convert):
    """The 5 bytes for C64 costume r, from the DOS one (decoded from the
    disk's $FF XOR, words little-endian)."""
    plain = make(r, (1, 2, 3, 0, 0))
    a, b = standing(plain, True), standing(dos, False)
    if not a or not b:
        raise ValueError("nothing drawn standing")
    (ax, ay), (bx, by) = box(a), box(b)
    dx, dy = (bx - ax) & ~1, by - ay        # (screen bytes hold 2 pixels)
    if not (-128 <= dx < 128 and -128 <= dy < 128):
        raise ValueError("shift out of range")
    votes = collections.defaultdict(collections.Counter)
    for (x, y), v in a.items():
        c = b.get((x + dx, y + dy))
        if c:
            votes[v][c] += 1
    colours = [votes[v].most_common(1)[0][0] if votes[v] else d
               for v, d in ((1, 12), (2, 3), (3, 0))]
    if make is convert0:
        # 3 is the C64's outline colour: the DOS art's dark blue. 1 (skin, the
        # tentacles' suckers) must not vanish into the actor's colour.
        colours[2] = 1
        if colours[0] == colours[1]:
            colours[0] = 12
    return bytes(colours + [dx & 255, dy & 255])


def entries(disks, dos_costumes):
    """{costume id: disk entry} for the costumes that can be taken.
    dos_costumes: {id: the DOS resource's bytes as on its disk (XOR $FF)}."""
    game = c64data.C64Game(*disks)
    if game.game == "zak":
        make, taken = convert, range(1, LAST + 1)
    elif game.game == "maniac" or game.game == "mm":
        make, taken = convert0, MM_TAKEN
    else:
        raise SystemExit("C64DISKS: Maniac Mansion or Zak McKracken disks")
    out = {}
    for i, chunk in sorted(dos_costumes.items()):
        if i not in taken or i >= len(game.costumes):
            continue
        room, off = game.costumes[i]
        if not room or not game.room_disk[room]:
            continue
        f = game.room_file(room)
        r = f[off:off + le(f, off)]
        try:
            if make is convert and r[5] & 0x7F != 0x57:
                continue
            five = params(r, bytes(x ^ 0xFF for x in chunk), make)
            new = make(r, five)
        except (IndexError, ValueError, KeyError, struct.error):
            continue
        # (the CoCo moves the source to the end, clear of what it writes)
        source = r + five
        out[i] = source + bytes(max(len(new), len(source)) + SCRATCH)
    return out
