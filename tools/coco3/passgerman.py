#!/usr/bin/env python3
"""A German Monkey Island (and menu) for the Passport to Adventure sampler.

    passgerman.py PASSPORT GERMAN_DEMO TEXT OUT

PASSPORT holds the sampler's 000.LFL, DISK01.LEC and 901, 902 and 904.LFL;
GERMAN_DEMO those files of the German Monkey Island demo; TEXT the German for
the sampler's lines (below). Writes OUT/english and OUT/german, each a game
directory: the same places on the disks for both, so a German disk can stand in
for an English one (the scripts and rooms are each as long as the longer of the
two, a ZZ block filling the other). The fonts, the same in both, are the
sampler's with the German letters of the demo's. Then

    make -f Makefile.coco3 m5lfldisks GAME=monkey PASS=1 V3_GAMEDIR=OUT/english \\
        PASS_GERMAN=OUT/german ...

TEXT, in UTF-8, has a `## SCRIPT` line for each script (SC90, LS203 room 53,
OC306 room 51, EN room 2), then a line for each of its strings, by number:

    12 Text            | is a new line, {2} and {3} the pauses, ^ the ellipsis,
                       " the sampler's quotes, {4} what the English has there
    12 =SC91 7         the German demo's: string 7 of its SC91
    12-20 =SC91 7      nine of them

and `## names`: an object's number and its name (@ keeps room for a longer one).
What it leaves out stays English.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""
import pathlib
import re
import struct
import sys

import v3data
import v4data
import v4script

LETTERS = "äöüÄÖÜß"
FONTS = (901, 902, 904)
LONGEST = 250                             # what the engine prints at once is 255
CODES = {"|": b"\xff\x01", "{2}": b"\xff\x02", "{3}": b"\xff\x03", "™": b"\x0f",
         "©": b"\x1c", '"': b"\x19"}


def oc_script(b):
    """Where an object's code starts (its verbs' first), and its verb table's
    offset words."""
    p, words = 19, []
    while b[p]:
        words.append(p + 1)
        p += 3
    return min([struct.unpack_from("<H", b, w)[0] for w in words], default=len(b)), words


def scripts(game):
    """{name: (block, where its instructions start)}"""
    out = {}
    for i in range(len(game.index["SC"])):
        b = game.resource("SC", i)
        if b:
            out[f"SC{i}"] = b, 6
    for room in game.picture_rooms():
        r = game.split_room(room)
        for tag, q, m in v4data.blocks(r["core"]):
            b = r["core"][q:q + m]
            if tag in ("EN", "EX"):
                out[f"{tag} room {room}"] = b, 6
            elif tag == "OC":
                out[f"OC{struct.unpack_from('<H', b, 6)[0]} room {room}"] = b, oc_script(b)[0]
        for k, b in r["scripts"].items():
            out[f"LS{k} room {room}"] = b, 7
    return out


def encode(text, english):
    own = re.findall(rb"\xff[\x04-\x07]..", english, re.S)
    out = b""
    for part in re.split(r"(\{\d\}|[|™©\"])", text):
        if part in CODES:
            out += CODES[part]
        elif part == "{4}":
            out += own.pop(0)
        elif part.startswith("{"):
            raise ValueError(f"{part} in {text!r}")
        else:
            out += part.encode("cp437")
    return out


def read_text(path, english, german):
    """({script: {number: bytes}}, {object: name})"""
    def strings(where, name):
        if name not in where:
            raise ValueError(f"{path}: no {name}")
        b, p = where[name]
        return [b[a:z] for a, z in v4script.Script(b, p).strings]
    text, names, here, now = {}, {}, None, None
    for n, line in enumerate(open(path, encoding="utf-8"), 1):
        line = line.rstrip("\r\n")
        if line.startswith("## "):
            here = line[3:]
            if here != "names":
                now, have = text.setdefault(here, {}), strings(english, here)
            continue
        if not line or line.startswith("#"):
            continue
        number, _, value = line.partition(" ")
        if here == "names":
            names[int(number)] = value.encode("cp437")
            continue
        first, _, last = number.partition("-")
        first, last = int(first), int(last or first)
        if last >= len(have):
            raise ValueError(f"{path}:{n}: {here} has {len(have)} strings")
        m = re.fullmatch(r"=(.+) (\d+)", value)
        for i in range(first, last + 1):
            # (the demo's quotes are `, which the sampler's fonts draw otherwise)
            now[i] = strings(german, m[1])[int(m[2]) + i - first].replace(b"`", b"\x19") if m \
                else encode(value, have[i])
            if len(now[i]) > max(LONGEST, len(have[i])):
                raise ValueError(f"{path}:{n}: {len(now[i])} characters, at most {LONGEST}")
    return text, names


def translate(block, start, new, name=None):
    b, moved = v4script.replace(block, start, new)
    if block[4:6] != b"OC":
        return b
    # an object: its verbs' code, its name and what comes after have moved
    _, words = oc_script(block)
    b = bytearray(b)
    for w in words:
        struct.pack_into("<H", b, w, moved(struct.unpack_from("<H", block, w)[0]))
    if name is not None:
        at = block[18]
        end = block.index(0, at)
        if min([struct.unpack_from("<H", block, w)[0] for w in words], default=len(block)) <= at:
            raise ValueError("an object's name after its code")
        by = len(name) - (end - at)
        b[at:end] = name
        for w in words:
            struct.pack_into("<H", b, w, struct.unpack_from("<H", b, w)[0] + by)
        struct.pack_into("<I", b, 0, len(b))
    return bytes(b)


def german_block(tag, b, room, text, names):
    """a block of a room's RO"""
    if tag == "OC":
        o = struct.unpack_from("<H", b, 6)[0]
        key, start, name = f"OC{o} room {room}", oc_script(b)[0], names.get(o)
    else:
        key, start, name = (f"LS{b[6]} room {room}", 7, None) if tag == "LS" else \
            (f"{tag} room {room}", 6, None)
    if name is None and key not in text:
        return b
    return translate(b, start, text.get(key, {}), name)


def rebuild(path, text, names, pictures):
    """The sampler's .LEC and index with room for both: (English, German,
    index)."""
    game = v4data.Game(str(path))
    lec = bytes(b ^ v4data.LEC_KEY for b in (path / "DISK01.LEC").read_bytes())
    index = bytearray((path / "000.LFL").read_bytes())
    at = {}                       # (room, offset in it): where the index has it
    number = {}
    for tag, p, _n in v4data.blocks(bytes(index)):
        if tag in v4data.KINDS:
            for i in range(struct.unpack_from("<H", index, p + 6)[0]):
                w = p + 8 + 5 * i
                room, off = struct.unpack_from("<BI", index, w)
                if room in game.rooms and (off or room):
                    at.setdefault((room, off), []).append(w + 1)
                    if tag == "0S":
                        number[room, off] = i
    outs = bytearray(), bytearray()
    starts = {}

    def add(a, b):
        """a in the English, b in the German; both to the longer's length."""
        size = max(len(a), len(b))
        while any(0 < size - len(x) < 6 for x in (a, b)):
            size += 1
        for out, x in zip(outs, (a, b)):
            out += x
            if size > len(x):
                out += struct.pack("<I2s", size - len(x), b"ZZ") + bytes(size - len(x) - 6)

    (tag, p, size), = v4data.blocks(lec)
    if tag != "LE" or p:
        raise ValueError("DISK01.LEC is not one LE block")
    for out in outs:
        out += lec[:6]
    for tag, q, n in v4data.blocks(lec, 6, size):
        if tag != "LF":
            if tag == "FO":
                fo = q
            add(lec[q:q + n], lec[q:q + n])
            continue
        room = struct.unpack_from("<H", lec, q + 6)[0]
        start = len(outs[0])
        starts[q] = start
        for out in outs:
            out += lec[q:q + 8]
        seen = set()
        for sub, r, m in v4data.blocks(lec, q + 8, q + n):
            block = lec[r:r + m]
            off = r - q - 8
            german = block
            for w in at.get((room, off), ()):
                struct.pack_into("<I", index, w, len(outs[0]) - start - 8)
            seen.add((room, off))
            if sub == "RO":
                parts = [(t, block[x:x + y]) for t, x, y in v4data.blocks(block, 6)]
                new = b"".join(pictures.get((room, t), b) if t not in ("OC", "LS", "EN", "EX")
                               else german_block(t, b, room, text, names) for t, b in parts)
                german = struct.pack("<I2s", len(new) + 6, b"RO") + new
            elif sub == "SC" and f"SC{number.get((room, off))}" in text:
                german = translate(block, 6, text[f"SC{number[room, off]}"])
            add(block, german)
        # (the index has old entries too, which point at nothing)
        lost = [k for k in at if k[0] == room and k not in seen
                and lec[q + 12 + k[1]:q + 14 + k[1]] in (b"SC", b"SO", b"CO")]
        if lost:
            raise ValueError(f"room {room}: no block where the index says {lost}")
        for out in outs:
            struct.pack_into("<I", out, start, len(out) - start)
    for out in outs:
        struct.pack_into("<I", out, 0, len(out))
        for i in range(out[fo + 6]):
            w = fo + 7 + 5 * i + 1
            struct.pack_into("<I", out, w, starts[struct.unpack_from("<I", lec, w)[0]])
    return (*(bytes(b ^ v4data.LEC_KEY for b in out) for out in outs), bytes(index))


# the menu's "Press F1 for help" is in its picture
HELP_ROOM, HELP_ROWS, HELP_COLS, HELP_X = 1, range(183, 191), range(96, 232), 116
HELP = {
    "F": "###### ##     ##     #####  ##     ##     ##    ",
    "1": "  ##    ###     ##     ##     ##     ##    #### ",
    "f": "  ####  ##    #####   ##     ##     ##     ##   ",
    "ü": "##  ##        ##  ## ##  ## ##  ## ##  ##  #####",
    "r": "              ## ### ###    ##     ##     ##    ",
    "H": "##  ## ##  ## ##  ## ###### ##  ## ##  ## ##  ##",
    "i": "  ##           ###     ##     ##     ##    #### ",
    "l": " ###     ##     ##     ##     ##     ##    #### ",
    "e": "               ####  ##  ## ###### ##      #####",
}


def encode_strip(rows):
    """v3data.decode_strip_ega's reverse, with two of its three runs."""
    flat = [row[x] for x in range(8) for row in rows]
    h, out, i = len(rows), bytearray(), 0
    while i < len(flat):
        def run(same, longest):
            n = 0
            while n < longest and i + n < len(flat) and same(i + n):
                n += 1
            return n
        one = run(lambda k: flat[k] == flat[i], 255)
        left = run(lambda k: flat[k] == flat[k - h], 255) if i >= h else 0
        if left > one:
            out += bytes([0x80 | left]) if left < 64 else bytes([0x80, left])
            i += left
        else:
            out += bytes([one << 4 | flat[i]]) if one < 8 else bytes([flat[i], one])
            i += one
    return bytes(out)


def help_line(picture, height):
    """The menu's picture with "F1 für Hilfe" instead."""
    count = (struct.unpack_from("<H", picture, 8)[0] - 2) // 2
    at = [*struct.unpack_from(f"<{count}H", picture, 8), struct.unpack_from("<H", picture, 6)[0]]
    strips = [picture[6 + a:6 + z] for a, z in zip(at, at[1:])]
    text = {}
    for i, c in enumerate("F1 für Hilfe"):
        for n, mark in enumerate(HELP.get(c, "")):
            if mark == "#":
                text[HELP_X + 8 * i + n % 7, HELP_ROWS[0] + n // 7] = True
    for s in range(HELP_COLS[0] // 8, HELP_COLS[-1] // 8 + 1):
        rows = v3data.decode_strip_ega(strips[s], 0, height)
        for y in HELP_ROWS:
            for x in range(8):
                rows[y][x] = 15 if (s * 8 + x, y) in text else 0 if rows[y][x] == 15 else rows[y][x]
        strips[s] = encode_strip(rows)
        if v3data.decode_strip_ega(strips[s], 0, height) != rows:
            raise ValueError("the menu's picture: a strip doesn't decode")
    offsets = [2 + 2 * count]
    for x in strips:
        offsets.append(offsets[-1] + len(x))
    new = struct.pack(f"<{count + 1}H", offsets[-1], *offsets[:-1]) + b"".join(strips)
    new += picture[6 + at[-1]:]
    return struct.pack("<I2s", 6 + len(new), b"BM") + new


CHARS = 21                                # a font: its bits a pixel, height, how many, offsets


def merge_font(own, other):
    """`own` with the German letters of `other`."""
    def glyph(f, c):
        n, = struct.unpack_from("<H", f, CHARS + 2)
        o = struct.unpack_from("<I", f, CHARS + 4 + 4 * c)[0] if c < n else 0
        if not o:
            return None
        o += CHARS
        return f[o:o + 4 + (f[o] * f[o + 1] * f[CHARS] + 7) // 8]
    if own[CHARS:CHARS + 2] != other[CHARS:CHARS + 2]:
        raise ValueError("the German demo's font is another size")
    out = bytearray(own)
    for c in LETTERS.encode("cp437"):
        g = glyph(other, c)
        if g is None:
            raise ValueError("the German demo's font lacks a letter")
        struct.pack_into("<I", out, CHARS + 4 + 4 * c, len(out) - CHARS)
        out += g
    struct.pack_into("<I", out, 0, struct.unpack_from("<I", own)[0] + len(out) - len(own))
    return bytes(out)


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    path, demo, text_file, out = map(pathlib.Path, sys.argv[1:])
    english, german = (v4data.Game(str(d)) for d in (path, demo))
    text, names = read_text(text_file, scripts(english), scripts(german))
    menu = english.split_room(HELP_ROOM)
    height = next(struct.unpack_from("<H", menu["core"], q + 8)[0]
                  for t, q, _ in v4data.blocks(menu["core"]) if t == "HD")
    en, de, index = rebuild(path, text, names,
                            {(HELP_ROOM, "BM"): help_line(menu["picture"], height)})
    for name, lec in (("english", en), ("german", de)):
        d = out / name
        d.mkdir(parents=True, exist_ok=True)
        (d / "DISK01.LEC").write_bytes(lec)
        (d / "000.LFL").write_bytes(index)
        for f in FONTS:
            (d / f"{f}.LFL").write_bytes(merge_font((path / f"{f}.LFL").read_bytes(),
                                                    (demo / f"{f}.LFL").read_bytes()))
    print(f"{sum(map(len, text.values()))} lines and {len(names)} names in German; "
          f"DISK01.LEC {len(en)} bytes")


if __name__ == "__main__":
    main()
