#!/usr/bin/env python3
"""SPUTM-CoCo game data converter (milestone M1).

Turns the player's own English Amiga Zak McKracken disks into the room files
the CoCo 3 engine reads. Nothing from the game ships with the port; this
tool runs on the player's PC.

    zakconv.py extract ZAK1.ADF ZAK2.ADF OUTDIR [--keep-sounds]

What it does, in order:

 1. Reads the Amiga OFS file system on both .adf images and pulls
    rooms/00.LFL-59.LFL, the same files MEGASPUTM's setup utility reads.
 2. Checks every file's size and checksum against the English table from
    MEGASPUTM's src/setup/mmsetup_core.c. Anything else is rejected.
 3. Undoes the XOR 0xFF obfuscation, so the 6809 never has to.
 4. Unless --keep-sounds is given, removes the Amiga sound resources (68000
    code and samples, unused on the CoCo) from the room files and rewrites
    the index so every other resource still points at the right place.
 5. Writes OUTDIR/rooms/NN.LFL and OUTDIR/manifest.json, and prints a report
    with sizes and how many 40-track double-sided disks the data needs.

Index layout (00.LFL, 1,916 bytes, little-endian, after de-obfuscation):
    magic u16, global object count u16, 780 global object bytes,
    then for rooms (61), costumes (40), scripts (155) and sounds (120):
    a count byte, one room-number byte per entry, one u16 offset per entry.
Each resource inside a room file starts with a u16 size.
"""

import argparse
import json
import os
import struct
import sys

# ---- Known-good English files: (room, size, checksum) -----------------------
# From MEGASPUTM src/setup/mmsetup_core.c, tables disk1_en and disk2_en.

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

INDEX_SIZE = 1916
NUM_GAME_OBJECTS = 780
NUM = {"room": 61, "costume": 40, "script": 155, "sound": 120}
RES_TYPES = ("room", "costume", "script", "sound")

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
    if len(data) != INDEX_SIZE:
        raise ConvertError(f"index is {len(data)} bytes, expected {INDEX_SIZE}")
    pos = 0
    magic, num_objects = struct.unpack_from("<HH", data, pos)
    pos += 4
    objects = data[pos:pos + NUM_GAME_OBJECTS]
    pos += NUM_GAME_OBJECTS
    tables = {}
    for kind in RES_TYPES:
        n = NUM[kind]
        count = data[pos]
        pos += 1
        rooms = list(data[pos:pos + n])
        pos += n
        offsets = list(struct.unpack_from(f"<{n}H", data, pos))
        pos += 2 * n
        tables[kind] = {"count": count, "room": rooms, "offset": offsets}
    assert pos == INDEX_SIZE
    return {"magic": magic, "num_objects": num_objects, "objects": bytes(objects), "tables": tables}


def build_index(index):
    out = bytearray(struct.pack("<HH", index["magic"], index["num_objects"]))
    out += index["objects"]
    for kind in RES_TYPES:
        t = index["tables"][kind]
        out.append(t["count"])
        out += bytes(t["room"])
        out += struct.pack(f"<{NUM[kind]}H", *t["offset"])
    assert len(out) == INDEX_SIZE
    return bytes(out)


def resources_in_room(index, room):
    """[(offset, kind, id)] for every resource stored in a room file. The room
    resource itself is at offset 0 of its own file."""
    found = [(0, "room", room)]
    for kind in ("costume", "script", "sound"):
        t = index["tables"][kind]
        for rid in range(NUM[kind]):
            if t["room"][rid] == room and rid < t["count"]:
                found.append((t["offset"][rid], kind, rid))
    return found


def check_layout(rooms, index):
    """Check every resource's u16 size against the room file.

    Returns a list of problems; empty means each resource fits in its file
    and resources do not overlap, with sizes counting their 2-byte header."""
    problems = []
    for room, data in sorted(rooms.items()):
        if room == 0:
            continue
        spans = {}
        for off, kind, rid in resources_in_room(index, room):
            if off + 2 > len(data):
                problems.append(f"{room:02d}.LFL: {kind} {rid} offset {off} past end of file")
                continue
            size = struct.unpack_from("<H", data, off)[0]
            if size < 2 or off + size > len(data):
                problems.append(f"{room:02d}.LFL: {kind} {rid} size {size} at {off} runs past the file")
            spans.setdefault(off, (size, kind, rid))
        ordered = sorted(spans.items())
        for (off, (size, kind, rid)), (noff, (_s, nkind, nrid)) in zip(ordered, ordered[1:]):
            if off + size > noff:
                problems.append(f"{room:02d}.LFL: {kind} {rid} at {off} (+{size}) overlaps {nkind} {nrid} at {noff}")
    return problems


def strip_sounds(rooms, index):
    """Remove sound resources from room files and fix up the index.

    Returns (new_rooms, new_index, removed_bytes_per_room)."""
    new_index = {**index, "tables": {k: {**v, "room": list(v["room"]), "offset": list(v["offset"])}
                                     for k, v in index["tables"].items()}}
    snd = new_index["tables"]["sound"]
    new_rooms = dict(rooms)
    removed = {}

    by_room = {}
    for sid in range(NUM["sound"]):
        room = snd["room"][sid]
        if room and sid < snd["count"]:
            by_room.setdefault(room, set()).add(snd["offset"][sid])

    for room, offsets in sorted(by_room.items()):
        if room not in rooms:
            raise ConvertError(f"sound resource in room {room}, which has no file")
        data = rooms[room]
        room_size = struct.unpack_from("<H", data, 0)[0]
        cuts = []
        for off in sorted(offsets):
            if off < room_size:
                raise ConvertError(f"{room:02d}.LFL: sound at {off} lies inside the room resource")
            size = struct.unpack_from("<H", data, off)[0]
            cuts.append((off, size))
        for (a, sa), (b, _sb) in zip(cuts, cuts[1:]):
            if a + sa > b:
                raise ConvertError(f"{room:02d}.LFL: sounds at {a} and {b} overlap")

        def shift(off):
            return off - sum(size for start, size in cuts if start < off)

        out = bytearray()
        pos = 0
        for start, size in cuts:
            out += data[pos:start]
            pos = start + size
        out += data[pos:]
        new_rooms[room] = bytes(out)
        removed[room] = len(data) - len(out)

        for kind in ("costume", "script"):
            t = new_index["tables"][kind]
            for rid in range(NUM[kind]):
                if t["room"][rid] == room:
                    if any(start <= t["offset"][rid] < start + size for start, size in cuts):
                        raise ConvertError(f"{room:02d}.LFL: {kind} {rid} lies inside a sound")
                    t["offset"][rid] = shift(t["offset"][rid])

    for sid in range(NUM["sound"]):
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

def extract(adf_paths, keep_sounds=False, log=print):
    tables = (DISK1_EN, DISK2_EN)
    raw = {}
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
                bad.append(f"{room:02d}.LFL checksum {got:04X}, expected {check:04X}")
                continue
            raw[room] = data
        if bad:
            hint = " (is this the English version, disk %d?)" % disk
            raise ConvertError(f"{os.path.basename(path)}{hint}:\n  " + "\n  ".join(bad))
        log(f"disk {disk}: {len(table)} files verified")

    rooms = {r: deobfuscate(d) for r, d in raw.items()}
    index = parse_index(rooms[0])
    problems = check_layout(rooms, index)
    if problems:
        raise ConvertError("resource layout check failed:\n  " + "\n  ".join(problems[:20]))
    log("resource layout checked: every resource fits its room file")

    removed = {}
    if not keep_sounds:
        rooms_s, index_s, removed = strip_sounds(rooms, index)
        index_bytes = build_index(index_s)
        rooms_s[0] = index_bytes
        # The stripped files must still pass the same layout check.
        problems = check_layout(rooms_s, parse_index(index_bytes))
        if problems:
            raise ConvertError("layout broken after stripping sounds:\n  " + "\n  ".join(problems[:20]))
        rooms = rooms_s
    return rooms, index, removed


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("extract", help="extract, verify and convert the room files")
    p.add_argument("adf1", help="English Zak McKracken Amiga disk 1")
    p.add_argument("adf2", help="English Zak McKracken Amiga disk 2")
    p.add_argument("outdir")
    p.add_argument("--keep-sounds", action="store_true", help="keep the Amiga sound resources")
    args = ap.parse_args()

    try:
        rooms, index, removed = extract((args.adf1, args.adf2), args.keep_sounds)
    except (ConvertError, OSError) as e:
        print(f"zakconv: {e}", file=sys.stderr)
        return 1

    os.makedirs(os.path.join(args.outdir, "rooms"), exist_ok=True)
    for room, data in sorted(rooms.items()):
        with open(os.path.join(args.outdir, "rooms", f"{room:02d}.LFL"), "wb") as f:
            f.write(data)

    original_total = sum(s for _r, s, _c in DISK1_EN + DISK2_EN)
    total = sum(len(d) for d in rooms.values())
    count, bins = disks_needed([len(d) for d in rooms.values()])
    sound_ids = sum(1 for sid in range(NUM["sound"])
                    if index["tables"]["sound"]["room"][sid] and sid < index["tables"]["sound"]["count"])
    manifest = {
        "language": "en",
        "sounds_stripped": not args.keep_sounds,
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
