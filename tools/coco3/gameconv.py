#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""SPUTM-CoCo game data converter (milestone M1).

Turns the player's own English Amiga disks of Zak McKracken or Maniac
Mansion into the room files the CoCo 3 engine reads. Nothing from the
games ships with the port; this tool runs on the player's PC.

    gameconv.py extract DISK1.ADF DISK2.ADF OUTDIR [--game zak|mm]
                        [--keep-sounds] [--accept-mismatch ROOM ...]

The game is recognised from disk 1 unless --game says which it is.

    gameconv.py dos FOLDER OUTDIR [--keep-sounds]

takes the enhanced PC version (EGA, 1988-89) in place of the Amiga disks: the
same engine and format. Its files can't be checked against a table, only
against their own index.

What it does, in order:

 1. Reads the Amiga OFS file system on both .adf images and pulls
    rooms/00.LFL-59.LFL, the same files MEGASPUTM's setup utility reads.
 2. Checks every file's size and checksum against the English table from
    MEGASPUTM's src/setup/mmsetup_core.c (Zak, main branch; Maniac
    Mansion, 1.x-mm branch). Anything else is rejected, unless
    a room is named with --accept-mismatch: its size must still match and
    its resources must still parse, but its checksum may differ (for a
    dump with a patched room). Such rooms are listed in the manifest.
 3. Undoes the XOR 0xFF obfuscation, so the 6809 never has to.
 4. Unless --keep-sounds is given, removes the Amiga sound resources (68000
    code and samples, unused on the CoCo) from the room files and rewrites
    the index so every other resource still points at the right place.
 5. Writes OUTDIR/rooms/NN.LFL and OUTDIR/manifest.json, and prints a report
    with sizes and how many 40-track double-sided disks the data needs.

Index layout (00.LFL, little-endian, after de-obfuscation; 1,916 bytes for
Zak, 1,988 for Maniac Mansion):
    magic u16, global object count u16 (780), one byte per global object,
    then for rooms, costumes, scripts and sounds: an entry count byte, one
    room-number byte per entry, one u16 offset per entry. Zak has 61, 40,
    155 and 120 entries; Maniac Mansion 61, 40, 179 and 120.
Each resource inside a room file starts with a u16 size.
"""

import hashlib
import argparse
import json
import os
import struct
import sys

# ---- Known-good English files: (room, size, checksum) -----------------------
# From MEGASPUTM src/setup/mmsetup_core.c, tables disk1_en and disk2_en:
# Zak from the main branch, Maniac Mansion from the 1.x-mm branch.

DISK1_EN = [
    (0, 1916, 0x8213), (15, 39185, 0x4931), (20, 17350, 0x554D),
    (21, 6988, 0x9902), (22, 12442, 0x5F65), (23, 36626, 0xD479),
    (24, 12845, 0x3A20), (25, 38932, 0x442D), (26, 30920, 0xA495),
    (27, 40773, 0x7D6E), (28, 57392, 0x4E32), (30, 31893, 0x3A2B),
    (32, 29825, 0x0BA3), (33, 40413, 0xBC6B), (34, 3265, 0xE7A2),
    (35, 37441, 0xE56A), (36, 16901, 0x3EE4), (38, 40110, 0x3686),
    (46, 17743, 0x4B86), (47, 51542, 0x5F85), (49, 18839, 0xD2EA),
    (50, 6609, 0x6576), (51, 14260, 0xADFB), (55, 9814, 0x6C53),
    (56, 6651, 0x9068), (57, 2255, 0xCDA9), (58, 5405, 0x03CB),
]

DISK2_EN = [
    (1, 57303, 0x11C0), (2, 34650, 0xA8C1), (3, 37526, 0xC199),
    (4, 11566, 0x5F5C), (5, 13338, 0xF945), (6, 17567, 0x32A0),
    (7, 24242, 0xFFF8), (8, 25134, 0x03F2), (9, 14310, 0xD0F8),
    (10, 31280, 0xD8EC), (11, 59788, 0xAD49), (12, 18903, 0x0DB9),
    (13, 36323, 0x435B), (14, 16662, 0x94CA), (16, 24615, 0xBDA4),
    (17, 22552, 0xA5D7), (18, 23101, 0x3911), (19, 13946, 0xD315),
    (29, 8012, 0x683F), (31, 23427, 0x48BF), (37, 42013, 0xD041),
    (39, 28217, 0xBAF6), (40, 16176, 0xC372), (41, 16451, 0x36E2),
    (42, 37740, 0xA1D4), (43, 16347, 0xD9B7), (44, 41846, 0x364D),
    (45, 7257, 0x62D7), (48, 5584, 0xB163), (52, 6933, 0x4385),
    (53, 18545, 0xFA0E), (54, 5097, 0x2A29), (59, 18875, 0xF576),
]

MM_DISK1_EN = [
    (0, 1988, 0xDD69), (30, 24926, 0x5EAB), (33, 21257, 0x1FF8),
    (40, 5177, 0xE4B1), (44, 33250, 0x53C8), (45, 16284, 0x7DA1),
    (49, 4710, 0xF024), (50, 6248, 0x978A), (51, 23349, 0x79F1),
    (53, 71634, 0x3DEC),
]

MM_DISK2_EN = [
    (1, 30581, 0x4B34), (2, 5103, 0x973A), (3, 11334, 0x3D4D),
    (4, 40861, 0x2B19), (5, 18561, 0xD0E0), (6, 13210, 0x253E),
    (7, 23597, 0x1BD9), (8, 12815, 0x1B1F), (9, 6871, 0xDA29),
    (10, 10289, 0xE716), (11, 12199, 0xC3C3), (12, 23914, 0x06D1),
    (13, 16369, 0x330F), (14, 4966, 0xFE87), (15, 11551, 0x9CA0),
    (16, 21756, 0x505C), (17, 31241, 0x82C9), (18, 11756, 0xCA59),
    (19, 11990, 0xDF3C), (20, 9461, 0xDE87), (21, 20473, 0x9234),
    (22, 7355, 0xA9FE), (23, 16858, 0x35CB), (24, 36731, 0x88E6),
    (25, 14062, 0x07B7), (26, 17456, 0x0302), (27, 14657, 0x9CBB),
    (28, 4672, 0xF5AD), (29, 22821, 0x4BD0), (31, 15006, 0xA243),
    (32, 7656, 0x1B6A), (34, 4994, 0xCF9F), (35, 10849, 0xDB19),
    (36, 9360, 0xF492), (37, 17128, 0xAB2B), (38, 19278, 0xE06F),
    (39, 2518, 0x3947), (41, 5564, 0x5858), (42, 6625, 0xD889),
    (43, 3138, 0xC19B), (44, 33250, 0x53C8), (46, 6651, 0x6954),
    (47, 20175, 0x8F94), (48, 4050, 0x9067), (52, 4014, 0x503E),
    (53, 71634, 0x3DEC),
]

GAMES = {
    "zak": {"name": "Zak McKracken", "disks": (DISK1_EN, DISK2_EN), "index_size": 1916,
            "num": {"room": 61, "costume": 40, "script": 155, "sound": 120}},
    "mm": {"name": "Maniac Mansion", "disks": (MM_DISK1_EN, MM_DISK2_EN), "index_size": 1988,
           "num": {"room": 61, "costume": 40, "script": 179, "sound": 120}},
}
NUM_GAME_OBJECTS = 780
RES_TYPES = ("room", "costume", "script", "sound")
NO_ROOM = (0, 0xFF)   # index entries with these room numbers are unused slots

# A 40-track double-sided disk: 40 tracks x 2 sides x 18 sectors x 256 bytes.
DISK_BYTES = 40 * 2 * 18 * 256
SECTOR = 256


class ConvertError(Exception):
    pass


# ---- Amiga OFS reader --------------------------------------------------------

class Adf:
    """Read-only access to an Amiga OFS floppy image (DD, 880K)."""

    BLOCK = 512
    ROOT = 880
    HASH_SIZE = 72
    T_HEADER, T_DATA = 2, 8
    ST_ROOT, ST_DIR, ST_FILE = 1, 2, 0xFFFFFFFD

    def __init__(self, data, name="adf"):
        self.data = data
        self.name = name
        if len(data) < (self.ROOT + 1) * self.BLOCK:
            raise ConvertError(f"{name}: too small for an Amiga floppy image")
        if data[:3] != b"DOS":
            raise ConvertError(f"{name}: no AmigaDOS boot block")
        if data[3] != 0:
            raise ConvertError(f"{name}: not an OFS disk (flags {data[3]})")
        if self.u32(self.ROOT, 0) != self.T_HEADER or self.u32(self.ROOT, 0x1FC) != self.ST_ROOT:
            raise ConvertError(f"{name}: root block not found")

    def block(self, n):
        off = n * self.BLOCK
        if n <= 0 or off + self.BLOCK > len(self.data):
            raise ConvertError(f"{self.name}: block {n} out of range")
        return self.data[off:off + self.BLOCK]

    def u32(self, n, offset):
        return struct.unpack_from(">I", self.block(n), offset)[0]

    @staticmethod
    def hash_name(name):
        h = len(name)
        for ch in name.upper():
            h = (h * 13 + ord(ch)) & 0x7FF
        return h % Adf.HASH_SIZE

    def lookup(self, dir_block, name):
        n = self.u32(dir_block, 0x18 + 4 * self.hash_name(name))
        seen = set()
        while n:
            if n in seen:
                raise ConvertError(f"{self.name}: loop in hash chain for {name}")
            seen.add(n)
            blk = self.block(n)
            length = blk[0x1B0]
            entry = blk[0x1B1:0x1B1 + length].decode("latin-1")
            if entry.upper() == name.upper():
                return n
            n = struct.unpack_from(">I", blk, 0x1F0)[0]
        return None

    def read_file(self, path):
        cur = self.ROOT
        parts = path.split("/")
        for i, part in enumerate(parts):
            n = self.lookup(cur, part)
            if n is None:
                raise ConvertError(f"{self.name}: {path} not found")
            sec_type = self.u32(n, 0x1FC)
            last = i == len(parts) - 1
            if not last and sec_type != self.ST_DIR:
                raise ConvertError(f"{self.name}: {'/'.join(parts[:i + 1])} is not a directory")
            if last and sec_type != self.ST_FILE:
                raise ConvertError(f"{self.name}: {path} is not a file")
            cur = n

        size = self.u32(cur, 0x144)
        out = bytearray()
        n = self.u32(cur, 0x10)            # first data block
        seq = 1
        while len(out) < size:
            if not n:
                raise ConvertError(f"{self.name}: {path} ends early ({len(out)} of {size} bytes)")
            blk = self.block(n)
            if struct.unpack_from(">I", blk, 0)[0] != self.T_DATA:
                raise ConvertError(f"{self.name}: {path} data block {n} has the wrong type")
            if struct.unpack_from(">I", blk, 8)[0] != seq:
                raise ConvertError(f"{self.name}: {path} data block {n} out of sequence")
            count = struct.unpack_from(">I", blk, 12)[0]
            take = min(count, 488, size - len(out))
            out += blk[24:24 + take]
            n = struct.unpack_from(">I", blk, 16)[0]
            seq += 1
        return bytes(out)


# ---- Checksum and obfuscation --------------------------------------------------

def megasputm_checksum(raw):
    """16-bit sum of little-endian words of the de-obfuscated bytes.

    Matches verifyMemory() in mmsetup_core.c, including its padding: an odd
    file gets a raw 0x00 byte appended, which reads back as 0xFF."""
    data = bytes(raw) + (b"\x00" if len(raw) % 2 else b"")
    total = 0
    for i in range(0, len(data), 2):
        total += (data[i] ^ 0xFF) | ((data[i + 1] ^ 0xFF) << 8)
    return total & 0xFFFF


def deobfuscate(raw):
    return bytes(b ^ 0xFF for b in raw)


# ---- Index ---------------------------------------------------------------------

def parse_index(data):
    """Read an index. Table sizes come from the index itself (each table's
    count byte), so this works for either game."""
    pos = 0
    if len(data) < 4:
        raise ConvertError("index is too short")
    magic, num_objects = struct.unpack_from("<HH", data, pos)
    pos += 4
    objects = data[pos:pos + num_objects]
    pos += num_objects
    tables = {}
    for kind in RES_TYPES:
        if pos >= len(data):
            raise ConvertError("index ends early")
        n = count = data[pos]
        pos += 1
        if pos + 3 * n > len(data):
            raise ConvertError("index ends early")
        rooms = list(data[pos:pos + n])
        pos += n
        offsets = list(struct.unpack_from(f"<{n}H", data, pos))
        pos += 2 * n
        tables[kind] = {"count": count, "room": rooms, "offset": offsets}
    if pos != len(data):
        raise ConvertError(f"index is {len(data)} bytes, its tables account for {pos}")
    return {"magic": magic, "num_objects": num_objects, "objects": bytes(objects), "tables": tables}


def build_index(index):
    out = bytearray(struct.pack("<HH", index["magic"], index["num_objects"]))
    out += index["objects"]
    for kind in RES_TYPES:
        t = index["tables"][kind]
        out.append(t["count"])
        out += bytes(t["room"])
        out += struct.pack(f"<{len(t['room'])}H", *t["offset"])
    return bytes(out)


def resources_in_room(index, room):
    """[(offset, kind, id)] for every resource stored in a room file. The room
    resource itself is at offset 0 of its own file."""
    found = [(0, "room", room)]
    for kind in ("costume", "script", "sound"):
        t = index["tables"][kind]
        for rid in range(len(t["room"])):
            if t["room"][rid] == room and rid < t["count"]:
                found.append((t["offset"][rid], kind, rid))
    return found


def nested_entry(off, kind, outer):
    """True when an entry starts inside another resource's span: a stray
    index entry pointing into another resource's data, not a resource of
    its own. It goes wherever its container goes. Zak's English index has
    two (sounds 111 and 104, inside other sounds); Maniac Mansion's has
    several (sounds 47, 48, 53 inside script 106, sound 55 inside script
    129, script 134 inside script 118)."""
    return True


def room_spans(data, index, room):
    """[(offset, size, kind, id)] sorted by offset, one per distinct offset."""
    spans = {}
    for off, kind, rid in resources_in_room(index, room):
        size = struct.unpack_from("<H", data, off)[0] if off + 2 <= len(data) else None
        spans.setdefault(off, (off, size, kind, rid))
    return [spans[k] for k in sorted(spans)]


def top_spans(data, index, room):
    """The room's real resources: (offset, size, kind, id) sorted by offset,
    leaving out stray entries (inside another resource or past the end)."""
    top = []
    for off, size, kind, rid in room_spans(data, index, room):
        if size is None or (top and off < top[-1][0] + top[-1][1]):
            continue
        top.append((off, size, kind, rid))
    return top


def check_layout(rooms, index):
    """Check every resource's u16 size against its room file.

    Returns (problems, notes). No problems means every resource fits in its
    file and no two overlap, with sizes counting their own 2-byte header.
    An entry that starts inside another resource, or a sound entry past the
    end of its file, is a stray index entry and reported as a note."""
    problems, notes = [], []
    for room, data in sorted(rooms.items()):
        if room == 0:
            continue
        cover = None                       # (end, kind, id, off) of the span reaching furthest
        for off, size, kind, rid in room_spans(data, index, room):
            if size is None:
                if kind == "sound":
                    # Maniac Mansion's sound 49: a stray entry, never a resource
                    notes.append(f"{room:02d}.LFL: sound {rid} offset {off} is past the end of the file")
                    continue
                problems.append(f"{room:02d}.LFL: {kind} {rid} offset {off} past end of file")
                continue
            if cover and off < cover[0]:
                if nested_entry(off, kind, (None, cover[1])):
                    notes.append(f"{room:02d}.LFL: {kind} {rid} at {off} points inside "
                                 f"{cover[1]} {cover[2]} at {cover[3]}")
                    continue
                problems.append(f"{room:02d}.LFL: {kind} {rid} at {off} overlaps "
                                f"{cover[1]} {cover[2]} at {cover[3]}")
                continue
            if size < 2 or off + size > len(data):
                problems.append(f"{room:02d}.LFL: {kind} {rid} size {size} at {off} runs past the file")
                continue
            if not cover or off + size > cover[0]:
                cover = (off + size, kind, rid, off)
    return problems, notes


def strip_sounds(rooms, index):
    """Remove sound resources from room files and fix up the index.

    Returns (new_rooms, new_index, removed_bytes_per_room)."""
    new_index = {**index, "tables": {k: {**v, "room": list(v["room"]), "offset": list(v["offset"])}
                                     for k, v in index["tables"].items()}}
    new_rooms = dict(rooms)
    removed = {}

    sound_rooms = {r for sid, r in enumerate(index["tables"]["sound"]["room"])
                   if r not in NO_ROOM and sid < index["tables"]["sound"]["count"]}
    for room in sorted(sound_rooms):
        if room not in rooms:
            raise ConvertError(f"sound resource in room {room}, which has no file")
        data = rooms[room]

        # Real resources only: stray entries (inside another resource, or
        # past the end of the file) go wherever their container goes.
        top = top_spans(data, index, room)
        cuts = [(off, size) for off, size, kind, _rid in top if kind == "sound"]
        for off, size, kind, rid in top:
            if kind == "sound":
                continue
            for start, length in cuts:
                if off < start + length and start < off + size:
                    raise ConvertError(f"{room:02d}.LFL: {kind} {rid} overlaps a sound at {start}")

        def shift(off):
            return off - sum(length for start, length in cuts if start < off)

        out = bytearray()
        pos = 0
        for start, length in cuts:
            out += data[pos:start]
            pos = start + length
        out += data[pos:]
        new_rooms[room] = bytes(out)
        removed[room] = len(data) - len(out)

        for kind in ("costume", "script"):
            t = new_index["tables"][kind]
            for rid in range(len(t["room"])):
                if t["room"][rid] == room:
                    t["offset"][rid] = shift(t["offset"][rid])

    snd = new_index["tables"]["sound"]
    for sid in range(len(new_index["tables"]["sound"]["room"])):
        snd["room"][sid] = 0
        snd["offset"][sid] = 0
    return new_rooms, new_index, removed


# ---- Disk sizing ---------------------------------------------------------------

def disks_needed(sizes, capacity=DISK_BYTES):
    """First-fit decreasing bin count, each file rounded up to whole sectors."""
    bins = []
    for size in sorted((-(-s // SECTOR) * SECTOR for s in sizes), reverse=True):
        if size > capacity:
            raise ConvertError("a room file is larger than a whole disk")
        for i, used in enumerate(bins):
            if used + size <= capacity:
                bins[i] += size
                break
        else:
            bins.append(size)
    return len(bins), bins


# ---- Command line --------------------------------------------------------------

def detect_game(adf_path):
    """'zak' or 'mm', from the size of disk 1's index file."""
    with open(adf_path, "rb") as f:
        adf = Adf(f.read(), os.path.basename(adf_path))
    try:
        size = len(adf.read_file("rooms/00.LFL"))
    except ConvertError:
        raise ConvertError(f"{os.path.basename(adf_path)}: no rooms/00.LFL - is this disk 1?")
    for key, game in GAMES.items():
        if game["index_size"] == size:
            return key
    raise ConvertError(f"{os.path.basename(adf_path)}: index is {size} bytes, "
                       "not Zak McKracken or Maniac Mansion (English Amiga)")


def finish(rooms, keep_sounds, log):
    """Check the rooms against their index, and take the sounds out."""
    index = parse_index(rooms[0])
    problems, notes = check_layout(rooms, index)
    if problems:
        raise ConvertError("resource layout check failed:\n  " + "\n  ".join(problems[:20]))
    for note in notes:
        log(f"note: {note}")
    log("resource layout checked: every resource fits its room file")

    removed = {}
    if not keep_sounds:
        rooms_s, index_s, removed = strip_sounds(rooms, index)
        index_bytes = build_index(index_s)
        rooms_s[0] = index_bytes
        # The stripped files must still pass the same layout check.
        problems, _notes = check_layout(rooms_s, parse_index(index_bytes))
        if problems:
            raise ConvertError("layout broken after stripping sounds:\n  " + "\n  ".join(problems[:20]))
        rooms = rooms_s
    return rooms, index, removed


def extract(adf_paths, keep_sounds=False, log=print, accept_mismatch=(), game=None):
    game = game or detect_game(adf_paths[0])
    tables = GAMES[game]["disks"]
    extract.game = game
    log(f"game: {GAMES[game]['name']}")
    raw = {}
    accepted = []
    for disk, (path, table) in enumerate(zip(adf_paths, tables), start=1):
        with open(path, "rb") as f:
            adf = Adf(f.read(), os.path.basename(path))
        bad = []
        for room, size, check in table:
            data = adf.read_file(f"rooms/{room:02d}.LFL")
            if len(data) != size:
                bad.append(f"{room:02d}.LFL is {len(data)} bytes, expected {size}")
                continue
            got = megasputm_checksum(data)
            if got != check:
                if room in accept_mismatch:
                    log(f"warning: {room:02d}.LFL checksum {got:04X}, expected {check:04X}; "
                        "accepted because of --accept-mismatch")
                    accepted.append({"file": f"{room:02d}.LFL", "checksum": f"{got:04X}",
                                     "expected": f"{check:04X}"})
                else:
                    bad.append(f"{room:02d}.LFL checksum {got:04X}, expected {check:04X}")
                    continue
            raw[room] = data
        if bad:
            hint = " (is this the English version, disk %d?)" % disk
            raise ConvertError(f"{os.path.basename(path)}{hint}:\n  " + "\n  ".join(bad))
        log(f"disk {disk}: {len(table)} files verified")

    rooms = {r: deobfuscate(d) for r, d in raw.items()}
    if len(rooms[0]) != GAMES[game]["index_size"]:
        raise ConvertError(f"index is {len(rooms[0])} bytes, expected {GAMES[game]['index_size']}")
    extract.accepted = accepted
    return finish(rooms, keep_sounds, log)


def mend_keypads(game, index, rooms):
    """The copies of Maniac Mansion that are sold today (GOG, Steam) have a crack against the
    steel door's codes in the script of every keypad: any code would do, if only its last
    digit was wrong. One byte puts it right (ScummVM, resource.cpp)."""
    if game != "mm":
        return False
    table = index["tables"]["script"]
    room, at = table["room"][44], table["offset"][44]
    data = rooms[room]
    script = data[at:at + struct.unpack_from("<H", data, at)[0]]
    if hashlib.md5(script).hexdigest() != "11adc9b47497b26ac2b9627e0982b3fe":
        return False
    rooms[room] = data[:at + 184] + b"\1" + data[at + 185:]
    return True


def extract_dos(folder, keep_sounds=False, log=print):
    """The same from the PC's version (the enhanced one, SCUMM v2 as the Amiga's: 1988-89).
    There is no table of good files for it: the index says which game it is, and every
    resource must fit its room."""
    names = {n.upper(): n for n in os.listdir(folder)}
    raw = {}
    for room in range(60):
        name = names.get(f"{room:02d}.LFL")
        if name:
            with open(os.path.join(folder, name), "rb") as f:
                raw[room] = f.read()
    if 0 not in raw:
        raise ConvertError(f"{folder}: no 00.LFL")
    game = next((g for g, v in GAMES.items() if v["index_size"] == len(raw[0])), None)
    if not game:
        raise ConvertError(f"00.LFL is {len(raw[0])} bytes: not the enhanced PC version of Zak McKracken "
                           "(1916) or Maniac Mansion (1988). The first PC versions are another format")
    index = parse_index(deobfuscate(raw[0]))
    for kind, n in GAMES[game]["num"].items():
        if index["tables"][kind]["count"] != n:
            raise ConvertError(f"the index has {index['tables'][kind]['count']} {kind}s, not {n}")
    # (the Amiga's Zak has a room 59 that the PC's hasn't: what counts is what the index names.
    # The rooms' own table has a disk there, not a room)
    missing = {r for k, t in index["tables"].items() if k != "room"
               for r in t["room"][:t["count"]] if r not in NO_ROOM} - set(raw)
    if missing:
        raise ConvertError("missing: " + ", ".join(f"{r:02d}.LFL" for r in sorted(missing)))
    log(f"game: {GAMES[game]['name']}, the PC version: {len(raw)} files")
    extract.game, extract.accepted = game, []
    extract.original = sum(map(len, raw.values()))
    rooms = {r: deobfuscate(d) for r, d in raw.items()}
    if mend_keypads(game, index, rooms):
        log("note: this copy's keypads were cracked (any code opened them if its last digit was "
            "wrong): mended")
    # Maniac Mansion's sound 2 has an offset that is no resource's (its size would be 18475
    # in what is left of 2347 bytes): as if there were none
    sounds = index["tables"]["sound"]
    for room in rooms:
        for off, size, kind, rid in top_spans(rooms[room], index, room) if room else ():
            if kind == "sound" and off + size > len(rooms[room]):
                log(f"note: {room:02d}.LFL: sound {rid} offset {off} is no resource's: left out")
                sounds["room"][rid] = sounds["offset"][rid] = 0
    rooms[0] = build_index(index)
    return finish(rooms, keep_sounds, log)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("extract", help="extract, verify and convert the room files")
    p.add_argument("adf1", help="English Amiga disk 1 (Zak McKracken or Maniac Mansion)")
    p.add_argument("adf2", help="English Amiga disk 2")
    p.add_argument("--game", choices=sorted(GAMES), help="which game (default: recognise it from disk 1)")
    p.add_argument("outdir")
    p.add_argument("--keep-sounds", action="store_true", help="keep the Amiga sound resources")
    p.add_argument("--accept-mismatch", type=int, action="append", default=[], metavar="ROOM",
                   help="accept a checksum mismatch for this room number (size must still match)")
    p = sub.add_parser("dos", help="convert the files of the enhanced PC version instead")
    p.add_argument("folder", help="its folder, with 00.LFL to 58.LFL (from all its disks together)")
    p.add_argument("outdir")
    p.add_argument("--keep-sounds", action="store_true", help="keep the PC sound resources")
    args = ap.parse_args()

    try:
        if args.cmd == "dos":
            rooms, index, removed = extract_dos(args.folder, args.keep_sounds)
        else:
            rooms, index, removed = extract((args.adf1, args.adf2), args.keep_sounds,
                                        accept_mismatch=set(args.accept_mismatch), game=args.game)
    except (ConvertError, OSError) as e:
        print(f"gameconv: {e}", file=sys.stderr)
        return 1

    os.makedirs(os.path.join(args.outdir, "rooms"), exist_ok=True)
    for room, data in sorted(rooms.items()):
        with open(os.path.join(args.outdir, "rooms", f"{room:02d}.LFL"), "wb") as f:
            f.write(data)

    game = GAMES[extract.game]
    seen = {}
    for r, size, _c in game["disks"][0] + game["disks"][1]:
        seen[r] = size              # rooms on both disks count once
    original_total = extract.original if args.cmd == "dos" else sum(seen.values())
    total = sum(len(d) for d in rooms.values())
    count, bins = disks_needed([len(d) for d in rooms.values()])
    sound_ids = sum(1 for sid in range(len(index["tables"]["sound"]["room"]))
                    if index["tables"]["sound"]["room"][sid] not in NO_ROOM
                    and sid < index["tables"]["sound"]["count"])
    manifest = {
        "game": extract.game,
        "language": "en",
        "sounds_stripped": not args.keep_sounds,
        "checksum_mismatches_accepted": extract.accepted,
        "files": {f"{r:02d}.LFL": len(d) for r, d in sorted(rooms.items())},
        "original_bytes": original_total,
        "bytes": total,
        "sound_bytes_removed": sum(removed.values()),
        "disks_40_track_ds": count,
        "disk_fill_bytes": bins,
    }
    with open(os.path.join(args.outdir, "manifest.json"), "w") as f:
        json.dump(manifest, f, indent=1)

    print(f"wrote {len(rooms)} files to {os.path.join(args.outdir, 'rooms')}")
    print(f"original data:   {original_total:,} bytes")
    if not args.keep_sounds:
        print(f"sounds removed:  {sum(removed.values()):,} bytes from {len(removed)} rooms ({sound_ids} sound ids)")
    print(f"converted data:  {total:,} bytes")
    print(f"40-track double-sided disks needed (uncompressed, data only): {count}")
    for i, used in enumerate(bins, 1):
        print(f"  disk {i}: {used:,} of {DISK_BYTES:,} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
