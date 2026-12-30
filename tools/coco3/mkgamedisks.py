#!/usr/bin/env python3
# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""CoCoSPUTM game disk packer (format 2, milestone M5).

Turns the room files from gameconv.py into a set of 40-track double-sided
CoCo disk images that the engine reads sector by sector, without Disk
BASIC:

    mkgamedisks.py GAMEDATA OUTDIR [--boot NAME=FILE ...] [--prefix ZAK]

GAMEDATA is gameconv.py's output folder (rooms/NN.LFL and manifest.json).
--boot files (the engine, as Disk BASIC binaries) go into a Disk BASIC file
system on the boot disk; the loader, SPUTM.BIN, is on its track 34 too, so
`DOS` starts the game (or, with Disk BASIC 1.0, `LOADM"SPUTM":EXEC`).

Every resource the engine loads - each room, costume and script - is stored
on its own, starting on a sector boundary, so it can be read straight into
the engine's resource heap (whose pages are 256 bytes, like sectors). A
directory on the boot disk says where each one is.

Disk layout (JVC, 80 tracks by default or 40 with --tracks 40, 2 sides,
18 sectors of 256 bytes):

  * boot disk (disk 1): side 0 holds the Disk BASIC file system: its
    directory on track 17 and the loader on track 0 (more tracks if the
    files need them; raw_start is the first track after them). Every other
    track of side 0 is booked in the FAT to a file named SCUM.DAT so Disk
    BASIC leaves it alone. The raw area is all of side 1, then side 0 from
    raw_start to track 39, skipping tracks 17 and 34 (the boot track), so the label (raw sector 0) is
    always at side 1, track 0, sector 1.
  * data disks (2, 3, ...): all of both sides is raw area, in track order:
    track 0 side 0, track 0 side 1, track 1 side 0, ...

Raw sector 0 of every disk is its label (16 bytes):
    0  "SPUTM"   5  format (2)   6  game ('Z' Zak, 'M' Maniac Mansion)
    7  disk number (1-based)     8  disk count
    9  directory entries (u16)   11 costume count   12 script count
    13 directory sectors          14 raw_start (boot disk's first raw track)
    15 sound entries (0 without --sounds)
    boot disk only, when the engine is on it (--engine):
    16 engine images   17 entry address (u16)   19.. each image's first
       block (u8); image i is directory entry `entries - images + i`
The boot disk's directory follows from raw sector 1, one 8-byte entry each:
    disk (u8, 0 = none), raw sector (u16), length (u16),
    checksum (u16: sum of the bytes, mod 65536), unused (u8)
The last directory byte is a mask of the disks that also hold the entry
at the same sector (bit 0 = disk 1): every costume and script is on every
disk with --share (the Makefile's default), so the engine takes them from the disk in
the drive and only rooms (and sounds, which are skipped) ask for a swap.
Entries 0-99 are rooms (entry 0 is the index's object table: one state
byte per global object); then costumes 0..; then scripts 0..; then, with
--sounds, sounds 0.. (each a one-sound bank from gamesound.single_bank,
stored after its room's other resources); then one entry for the C64
version's sounds (c64data.py blob, with --c64: for an xSID; empty
without); then the
engine's images (tools/coco3/engineimg.py), which the loader (SPUTM.BIN)
puts in their memory blocks. They come first on the boot disk.

The resources are stored with the bytes the original game has (XORed with
$FF, words little-endian): the engine converts them as it loads them
(res_normalize.asm). The object table (entry 0) and the sound banks are made
here. --preconverted does the conversion here instead, for the milestone
test programs (m3, m4), which have no converter: every resource's size
word; in a room its header words and the object image offsets; in a
costume every word the engine reads (big_endian_costume). Object headers
keep the original order either way (some object images run on into them)
and are read with OBJ_ID and OBJ_SIZE (src/vm.h).

All numbers in the label and directory are big-endian.
"""

import argparse
import collections
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gameconv  # noqa: E402
import gamesound  # noqa: E402
import mkdsk
import c64data  # noqa: E402

SECTOR = mkdsk.SECTOR_SIZE
SECTORS = mkdsk.SECTORS
FORMAT = 2
GAME_CODE = {"zak": b"Z", "mm": b"M"}
NO_EFFECTS = False            # --no-effects: store only the music
ROOM_ENTRIES = 100
ENTRY = struct.Struct(">BHHHB")
LOADER = "SPUTM.BIN"           # also on the boot track, for DOS
DIR_TRACK = 17                # Disk BASIC's directory track, never raw
ROOM_HEADER_WORDS = (0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 24, 26)


# ---- byte order ------------------------------------------------------------

def swap16(buf, off):
    buf[off], buf[off + 1] = buf[off + 1], buf[off]


def big_endian_room(data):
    """A room resource with the fields the engine reads as words swapped."""
    b = bytearray(data)
    n = b[20]
    obj_headers = []
    for i in range(n):
        lsb, msb = b[28 + 2 * n + 2 * i], b[28 + 2 * n + 2 * i + 1]
        obj_headers.append(msb * 256 + lsb)
    for off in ROOM_HEADER_WORDS:
        swap16(b, off)
    for i in range(n):
        swap16(b, 28 + 2 * i)                 # image offsets
    # Object headers stay little-endian: some object images run past their
    # data into the headers (as in the original), so changing them would
    # change those pictures. The engine reads their words with OBJ_ID and
    # OBJ_SIZE (vm.h).
    return bytes(b)


def costume_words(d):
    """Offsets of the words the engine reads from a costume: the header's
    command offset, 16 level table offsets and the animation offsets; each
    animation's level mask; each level table's cel offsets (a table runs to
    the next one, the last to the first cel); each cel's six header words."""
    def w(o):
        return struct.unpack_from("<H", d, o)[0]
    words = {7}
    words.update(9 + 2 * i for i in range(16))
    n_anim = d[4] + 1
    words.update(41 + 2 * i for i in range(n_anim))
    for i in range(n_anim):
        a = w(41 + 2 * i)
        if a and a + 1 < len(d):
            words.add(a)
    tables = sorted(set(w(9 + 2 * i) for i in range(16)))
    cels = set()
    first_cel = len(d)
    for k, t in enumerate(tables):
        end = tables[k + 1] if k + 1 < len(tables) else None
        o = t
        while o + 1 < len(d) and (o < end if end is not None else o < first_cel):
            words.add(o)
            c = w(o)
            if c and c + 12 <= len(d):
                cels.add(c)
                first_cel = min(first_cel, c)
            o += 2
    for c in cels:
        words.update(c + 2 * i for i in range(6))
    return words


def big_endian_costume(data):
    """A costume with every word the engine reads swapped."""
    b = bytearray(data)
    for off in sorted(costume_words(bytes(data))):
        swap16(b, off)
    swap16(b, 0)
    return bytes(b)


def big_endian_size_only(data):
    b = bytearray(data)
    swap16(b, 0)
    return bytes(b)


# ---- layout ----------------------------------------------------------------

def raw_tracks(boot, raw_start):
    if boot:
        return [(t, 1) for t in range(mkdsk.TRACKS)] + \
               [(t, 0) for t in range(raw_start, mkdsk.TRACKS) if t not in (DIR_TRACK, mkdsk.BOOT_TRACK)]
    return [(t, s) for t in range(mkdsk.TRACKS) for s in range(mkdsk.SIDES)]


def raw_sector(boot, raw_start, index):
    track, side = raw_tracks(boot, raw_start)[index // SECTORS]
    return track, side, index % SECTORS + 1


def capacity(boot, raw_start):
    return len(raw_tracks(boot, raw_start)) * SECTORS


def checksum(data):
    return sum(data) & 0xFFFF


def collect(gamedata, sounds=False, preconverted=False):
    """[(entry kind, id, bytes)] in the order of the original room files, and
    the costume, script and sound counts. With `sounds`, each sound becomes a
    one-sound bank (gamesound.single_bank) stored with its room."""
    rooms = {}
    room_dir = os.path.join(gamedata, "rooms")
    for name in sorted(os.listdir(room_dir)):
        if name.upper().endswith(".LFL"):
            with open(os.path.join(room_dir, name), "rb") as f:
                rooms[int(name[:2])] = f.read()
    index = gameconv.parse_index(rooms[0])
    tables = index["tables"]
    out = [("room", 0, bytes(index["objects"]), 0)]
    skipped = []
    for r in sorted(rooms):
        if r == 0:
            continue
        data = rooms[r]
        end = 0
        for off, kind, rid in sorted(gameconv.resources_in_room(index, r)):
            if off < end:
                # a stray index entry pointing into the resource before it
                # (gameconv.py reports these); not a resource of its own
                skipped.append(f"{kind} {rid} (room {r})")
                continue
            if off + 2 > len(data):
                # an index entry past the end of its file (Maniac Mansion)
                skipped.append(f"{kind} {rid} (room {r}, past the end)")
                continue
            size = struct.unpack_from("<H", data, off)[0]
            end = off + size
            if kind == "sound":
                if sounds and rid < gamesound.NUM_SOUNDS:
                    bank = gamesound.single_bank(rooms, rid)
                    if bank and NO_EFFECTS and bank[9] != 2:
                        bank = None           # an effect, and effects are off: music only
                    if bank:
                        out.append(("sound", rid, bank, r))
                continue
            chunk = data[off:off + size]
            if len(chunk) != size:
                raise ValueError(f"{kind} {rid} in room {r} runs past the file")
            if not preconverted:
                chunk = gameconv.deobfuscate(chunk)        # back to the file's bytes
            elif kind == "room":
                chunk = big_endian_room(chunk)
            elif kind == "costume":
                chunk = big_endian_costume(chunk)
            else:
                chunk = big_endian_size_only(chunk)
            out.append((kind, rid if kind != "room" else r, chunk, r))
    if sounds and gamesound.PCJR and not any(k == "sound" for k, *_ in out):
        # the game data is the PC version's, or has no sounds: the DOS version's
        # own PCjr sounds, all of them, each after its room's other resources
        last = {o[3]: i for i, o in enumerate(out)}
        extra = collections.defaultdict(list)
        for rid, resource in sorted(gamesound.PCJR.items()):
            room = gamesound.PCJR_ROOM[rid]
            if rid < gamesound.NUM_SOUNDS and room in last:
                extra[last[room]].append(("sound", rid, gamesound.pcjr_bank(resource), room))
        out = [o for i, entry in enumerate(out) for o in [entry] + extra[i]]
    if sounds and not any(k == "sound" for k, *_ in out):
        print("WARNING: no sounds: the game will be silent (PCJRDIR= is the PC version's folder)")
    if skipped:
        print("stray index entries left out: " + ", ".join(skipped))
    n_sounds = min(tables["sound"]["count"], gamesound.NUM_SOUNDS) if sounds else 0
    collect.rooms = rooms                # (for room_links)
    return out, tables["costume"]["count"], tables["script"]["count"], n_sounds


def room_links(rooms):
    """{room: Counter(target room)} from loadRoomWithEgo in object and room scripts."""
    index=gameconv.parse_index(rooms[0])
    g=collections.defaultdict(collections.Counter)
    for r,data in rooms.items():
        if r==0: continue
        spans=[]
        for off,kind,rid in gameconv.resources_in_room(index,r):
            if off+2>len(data): continue
            size=struct.unpack_from('<H',data,off)[0]
            if kind=='script': spans.append((off+4,off+size))
            if kind=='room':
                room=data[off:off+size]
                n=room[20]
                for i in range(n):
                    p=28+2*n+2*i
                    if p+2>len(room): break
                    h=struct.unpack_from('<H',room,p)[0]
                    if h+2>len(room): continue
                    hs=struct.unpack_from('<H',room,h)[0]
                    spans.append((off+h+15,off+h+hs))   # (past the header fields)
        for a,b in spans:
            for i in range(a,min(b,len(data))-3):
                op=data[i]
                if op==0x24 and data[i+3] in rooms and data[i+3]!=r: g[r][data[i+3]]+=1
                elif op==0xA4 and data[i+2] in rooms and data[i+2]!=r: g[r][data[i+2]]+=1
    return g

def walk_order(rooms, start, links):
    """Rooms in the order of a walk over the exits (breadth first, the
    most-used exits first) from `start`, then any not reached, by number:
    rooms you walk between end up next to each other on the disks."""
    near = collections.defaultdict(collections.Counter)
    for a, targets in links.items():
        for b, n in targets.items():
            if a and b:
                near[a][b] += n
                near[b][a] += n
    order, seen = [], set()
    for root in list(start) + sorted(rooms):
        if root in seen or root == 0 or root not in rooms:
            continue
        queue = [root]
        seen.add(root)
        while queue:
            r = queue.pop(0)
            order.append(r)
            for b, _n in sorted(near[r].items(), key=lambda x: (-x[1], x[0])):
                if b not in seen and b in rooms:
                    seen.add(b)
                    queue.append(b)
    return order


def entry_number(kind, rid, n_costumes, n_scripts=0):
    if kind == "room":
        return rid
    if kind == "costume":
        return ROOM_ENTRIES + rid
    if kind == "sound":
        return ROOM_ENTRIES + n_costumes + n_scripts + rid
    return ROOM_ENTRIES + n_costumes + rid


def sd_sector(index):
    split = 35 * SECTORS
    if index < split:
        return index // SECTORS, 1, (index % SECTORS) + 1
    lsn = index + split
    return lsn // (mkdsk.SIDES * SECTORS), (lsn // SECTORS) % mkdsk.SIDES, (lsn % SECTORS) + 1


def build(game, gamedata, boot_files=(), engine=None, sounds=False, first=(), share=True,
          walk=True, c64=None, extra=(), preconverted=False, c64_actors=None, sd=False):
    resources, n_costumes, n_scripts, n_sounds = collect(gamedata, sounds, preconverted)
    if c64_actors:
        import c64actors
        taken = c64actors.entries(c64_actors, {r[1]: r[2] for r in resources if r[0] == "costume"})
        resources = [type(r)((r[0], r[1], taken[r[1]]) + tuple(r[3:]))
                     if r[0] == "costume" and r[1] in taken else r for r in resources]
        print(f"C64 characters: {len(taken)} costumes")
    images = engine["images"] if engine else []
    # the entry after the sounds: the C64 versions' sounds (c64data.py
    # blob), for an xSID; empty (disk 0) without them
    c64_entry = ROOM_ENTRIES + n_costumes + n_scripts + n_sounds
    # `extra`: entries between the C64 one and the engine's images (None: not
    # there). They go on every disk, as the shared costumes and scripts do.
    n_entries = c64_entry + 1 + len(extra) + len(images)
    first_image = c64_entry + 1 + len(extra)
    engine_res = []
    for i, img in enumerate(images):
        with open(img["file"], "rb") as f:
            engine_res.append((first_image + i, f.read()))
    dir_sectors = -(-(n_entries * ENTRY.size) // SECTOR)

    # boot disk Disk BASIC files first, to know where the raw area can start
    boot = mkdsk.Disk()
    mkdsk.format_decb(boot)
    for name, payload in boot_files:
        mkdsk.add_decb_file(boot, name, payload)
        if engine and name == boot_files[0][0]:
            mkdsk.write_boot_track(boot, payload)
    fat = bytearray(boot.read_sector(mkdsk.DIR_TRACK, 0, mkdsk.FAT_SECTOR)[:mkdsk.GRANULES])
    used_tracks = [mkdsk.granule_location(g)[0] for g in range(mkdsk.GRANULES) if fat[g] != 0xFF]
    raw_start = max([1] + [t + 1 for t in used_tracks if t != DIR_TRACK])
    reserve_raw_tracks(boot, raw_start)

    # Shared first: every costume and script, wanted from any room, goes on
    # every disk in the same place (right after the boot disk's directory;
    # the same sectors stay empty on the data disks), so the engine reads
    # them from whichever disk is in the drive. The directory's last byte
    # says which disks have a copy (bit 0 = disk 1).
    placed = {}
    shared = set()
    disk, used = 1, 1 + dir_sectors
    if share:
        for kind, rid, chunk, _room in resources:
            if kind in ("costume", "script"):
                e = entry_number(kind, rid, n_costumes, n_scripts)
                placed[e] = (1, used, chunk)
                shared.add(e)
                used += -(-len(chunk) // SECTOR)
    for i, chunk in enumerate(extra):
        if chunk:
            e = c64_entry + 1 + i
            placed[e] = (1, used, chunk)
            shared.add(e)
            used += -(-len(chunk) // SECTOR)
    data_start = used                 # where data disks' own resources begin
    if c64:
        engine_res = engine_res + [(c64_entry, c64)]
    for e, chunk in engine_res:
        placed[e] = (1, used, chunk)
        used += -(-len(chunk) // SECTOR)
    if used > (65535 if sd else capacity(True, raw_start)):
        raise ValueError("the engine doesn't fit on the boot disk")
    # Then the resources listed in `first` (the ones the game loads before
    # play begins: its intro, title music, first room), in that order, so
    # the opening plays from the boot disk; then each room with the rest of
    # its resources, kept together on one disk, in the order of the files.
    by_entry = {entry_number(kind, rid, n_costumes, n_scripts): (kind, rid, chunk)
                for kind, rid, chunk, _room in resources}
    early = []
    for what, n in first:
        e = int(n) if what == "entry" else ROOM_ENTRIES + n_costumes + n_scripts + int(n)
        if e in by_entry and e not in early:
            early.append(e)
    for e in early:
        if e in placed:
            continue                  # (shared: already on every disk)
        kind, rid, chunk = by_entry[e]
        need = -(-len(chunk) // SECTOR)
        if used + need > (65535 if sd else capacity(True, raw_start)):
            break
        placed[e] = (1, used, chunk)
        used += need
    groups = []
    for kind, rid, chunk, room in resources:
        if entry_number(kind, rid, n_costumes, n_scripts) in placed:
            continue
        if not groups or groups[-1][0] != room:
            groups.append((room, []))
        groups[-1][1].append((kind, rid, chunk))
    groups = [(room, items) for room, items in groups if items]
    # Rooms in walking order from where play starts (the opening's rooms),
    # so neighbouring rooms share a disk (room 0's group stays first).
    links = room_links(collect.rooms)
    if walk:
        start = [e for e in early if e < ROOM_ENTRIES]
        rank = {r: i for i, r in enumerate(walk_order(collect.rooms, start, links))}
        groups.sort(key=lambda g: (g[0] != 0, rank.get(g[0], 999)))
    free = {1: (65535 if sd else capacity(True, raw_start)) - used}
    nxt = {1: used}
    disk = 1
    stored = {}                          # (disk, a sound's bytes): where (many are the same)
    for room, items in groups:
        new = {c if k == "sound" else (k, r): c for k, r, c in items if (disk, c) not in stored}
        need = sum(-(-len(c) // SECTOR) for c in new.values())
        if not sd and need > capacity(False, raw_start) - data_start:
            raise ValueError(f"room {room} and its resources are larger than a disk")
        # in order: rooms that follow each other in the game files tend to
        # be played together, so a new disk only when this one is full
        target = disk if free[disk] >= need else None
        if not items:
            continue
        if target is None:
            disk += 1
            free[disk] = capacity(False, raw_start) - data_start
            nxt[disk] = data_start
            target = disk
        at = nxt[target]
        for kind, rid, chunk in items:
            e = entry_number(kind, rid, n_costumes, n_scripts)
            if (target, chunk) in stored:
                placed[e] = (target, stored[target, chunk], chunk)
                continue
            if kind == "sound":
                stored[target, chunk] = nxt[target]
            placed[e] = (target, nxt[target], chunk)
            nxt[target] += -(-len(chunk) // SECTOR)
        free[target] -= nxt[target] - at
    count = disk
    room_disk = {e: dn for e, (dn, _s, _c) in placed.items() if e < ROOM_ENTRIES}
    pairs = [(a, b) for a, t in links.items() for b in t if a and b]
    build.crossing = (sum(1 for a, b in pairs if room_disk.get(a) and room_disk.get(b)
                          and room_disk[a] != room_disk[b]), len(pairs))

    if sd and placed:
        max_sec = max(sec + -(-len(chunk) // SECTOR) for _, sec, chunk in placed.values())
        end_lsn = max(max_sec, 35 * SECTORS) + 35 * SECTORS
        total_tracks = max(mkdsk.TRACKS, (end_lsn + mkdsk.SIDES * SECTORS - 1) // (mkdsk.SIDES * SECTORS))
        if total_tracks > boot.tracks:
            boot.data.extend(b"\xFF" * (total_tracks * mkdsk.SIDES * SECTORS * SECTOR - len(boot.data)))
            boot.tracks = total_tracks

    disks = []
    for n in range(1, count + 1):
        d = boot if n == 1 else mkdsk.Disk()
        is_boot = n == 1
        place_fn = (lambda idx: sd_sector(idx)) if sd else (lambda idx: raw_sector(is_boot, raw_start, idx))
        label = bytearray(SECTOR)
        label[0:16] = (b"SPUTM" + bytes([FORMAT]) + GAME_CODE[game] +
                       bytes([n, count]) + struct.pack(">H", n_entries if is_boot else 0) +
                       bytes([n_costumes, n_scripts, dir_sectors if is_boot else 0, raw_start,
                              n_sounds]))
        if is_boot and images:
            label[16] = len(images)
            label[17:19] = struct.pack(">H", engine["entry"])
            for i, img in enumerate(images):
                label[19 + i] = img["block"]
        d.write_sector(*place_fn(0), bytes(label))
        if is_boot:
            directory = bytearray(dir_sectors * SECTOR)
            every = (1 << count) - 1
            for e, (dn, sec, chunk) in placed.items():
                ENTRY.pack_into(directory, e * ENTRY.size, dn, sec, len(chunk), checksum(chunk),
                                every if e in shared else 0)
            for i in range(dir_sectors):
                d.write_sector(*place_fn(1 + i), bytes(directory[i * SECTOR:(i + 1) * SECTOR]))
        for e, (dn, sec, chunk) in placed.items():
            if dn != n and e not in shared:
                continue
            for i in range(0, len(chunk), SECTOR):
                d.write_sector(*place_fn(sec + i // SECTOR), chunk[i:i + SECTOR])
        disks.append(d.image())
    return disks, placed, raw_start


def reserve_raw_tracks(disk, raw_start):
    """Book every granule from raw_start on to a file SCUM.DAT."""
    if raw_start > DIR_TRACK:                # (gamedisk.c counts on it)
        raise ValueError("the Disk BASIC files run past track 17")
    fat = bytearray(disk.read_sector(mkdsk.DIR_TRACK, 0, mkdsk.FAT_SECTOR))
    chain = [g for g in range(mkdsk.GRANULES)
             if mkdsk.granule_location(g)[0] >= raw_start and fat[g] == 0xFF]   # (track 17 has none)
    if not chain:
        return
    for i, g in enumerate(chain):
        fat[g] = chain[i + 1] if i + 1 < len(chain) else 0xC0 | mkdsk.SECTORS_PER_GRANULE
    disk.write_sector(mkdsk.DIR_TRACK, 0, mkdsk.FAT_SECTOR, bytes(fat))
    entry = b"SCUM    DAT" + bytes([0x03, 0x00, chain[0]]) + struct.pack(">H", SECTOR)
    entry += b"\x00" * (32 - len(entry))
    for s in range(mkdsk.DIR_FIRST_SECTOR, mkdsk.DIR_LAST_SECTOR + 1):
        sector = bytearray(disk.read_sector(mkdsk.DIR_TRACK, 0, s))
        for e in range(SECTOR // 32):
            if sector[e * 32] in (0x00, 0xFF):
                sector[e * 32:(e + 1) * 32] = entry
                disk.write_sector(mkdsk.DIR_TRACK, 0, s, bytes(sector))
                return
    raise ValueError("directory full")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("gamedata")
    ap.add_argument("outdir")
    ap.add_argument("--boot", action="append", default=[], metavar="NAME=FILE",
                    help="a file for the boot disk's Disk BASIC file system")
    ap.add_argument("--prefix", help="disk image name prefix (default: the game, ZAK or MM)")
    ap.add_argument("--engine", help="images.json from engineimg.py: put the engine on the boot disk")
    ap.add_argument("--share", action="store_true",
                    help="also copy every costume and script onto every disk (Makefile SHARE=1)")
    ap.add_argument("--file-order", action="store_true",
                    help="rooms in the order of the game files, not in walking order")
    ap.add_argument("--tracks", type=int, default=80, choices=(40, 80),
                    help="tracks per side (DISK_TRACKS): 80 (default) or 40")
    ap.add_argument("--sounds", action="store_true",
                    help="store every sound (GAMEDATA from gameconv.py extract --keep-sounds)")
    ap.add_argument("--first", metavar="FILE",
                    help="resources to put first on the boot disk, in order: lines 'entry N' "
                         "(directory entry) or 'sound N' (sound id), as logged by mame_m5_test.lua")
    ap.add_argument("--preconverted", action="store_true",
                    help="convert the resources here (for the m3 and m4 test programs)")
    ap.add_argument("--no-effects", action="store_true",
                    help="with --sounds, store only the music: no sound effects (SOUND_EFFECTS=0)")
    ap.add_argument("--no-fm", action="store_true", help="music without SuperSprite FM+ versions")
    ap.add_argument("--no-ay", action="store_true", help="music without AY-3-8913 versions")
    ap.add_argument("--pcjr", metavar="DOSDIR",
                    help="the DOS version's directory (00.LFL ...): its PCjr music and effects, "
                         "played on the Games Master or Speech/Sound Cartridge")
    ap.add_argument("--pcjr-drv", metavar="FILE",
                    help="the v2 PCjr player overlay (DRV_PCJR.BIN): the entry after the C64 sounds; "
                         "the engine loads it at start-up (sound.c)")
    ap.add_argument("--c64-actors", nargs=2, metavar=("DISK1", "DISK2"),
                    help="take the C64 version's characters (Zak and MM; Makefile C64DISKS)")
    ap.add_argument("--c64", nargs=2, metavar=("DISK1", "DISK2"),
                    help="the C64 version's two .d64 sides: its sounds for an xSID (on the boot disk)")
    ap.add_argument("--sd", action="store_true",
                    help="pack everything into one CoCoSDC LBA .DSK image (<PREFIX>_SD.DSK)")
    args = ap.parse_args()
    mkdsk.TRACKS = args.tracks
    global NO_EFFECTS
    NO_EFFECTS = args.no_effects
    gamesound.WITH_FM = not args.no_fm
    gamesound.WITH_AY = not args.no_ay

    with open(os.path.join(args.gamedata, "manifest.json")) as f:
        game = json.load(f).get("game", "zak")
    boot_files = []
    for spec in args.boot:
        name, _, path = spec.partition("=")
        with open(path, "rb") as f:
            boot_files.append((name, f.read()))
    engine = None
    if args.engine:
        with open(args.engine) as f:
            engine = json.load(f)
    first = []
    if args.first:
        with open(args.first) as f:
            first = [line.split() for line in f if line.strip() and not line.startswith("#")]
    if args.pcjr:
        import pcjrsound
        gamesound.PCJR = pcjrsound.load_sounds(args.pcjr)
        gamesound.PCJR_ROOM = pcjrsound.load_sounds.rooms
        print(f"PCjr sounds from the DOS version: {len(gamesound.PCJR)}")
    c64 = None
    if args.c64:
        g = c64data.C64Game(*args.c64)
        if (g.game == "mm") != (game == "mm"):
            raise SystemExit(f"--c64: those disks are {g.game}, not {game}")
        c64 = c64data.blob(g)
        print(f"C64 sounds for an xSID: {len(c64):,} bytes")
    disks, placed, raw_start = build(game, args.gamedata, boot_files, engine, args.sounds, first,
                                     args.share, not args.file_order, c64,
                                     [open(args.pcjr_drv, "rb").read()] if args.pcjr_drv else (),
                                     args.preconverted, args.c64_actors, sd=args.sd)
    os.makedirs(args.outdir, exist_ok=True)
    prefix = args.prefix or game.upper()
    for n, image in enumerate(disks, 1):
        path = os.path.join(args.outdir, f"{prefix}_SD.DSK" if args.sd else f"{prefix}{n}.DSK")
        with open(path, "wb") as f:
            f.write(image)
        on = [c for d, _s, c in placed.values() if d == n]
        size = sum(len(c) for c in on)
        cap = (len(image) - len(mkdsk.JVC_HEADER)) if args.sd else capacity(n == 1, raw_start) * SECTOR
        print(f"{path}: {len(on)} resources, {size:,} bytes of {cap:,}")
    print(f"boot disk raw area from track {raw_start}; "
          f"{build.crossing[0]} of {build.crossing[1]} exits lead to another disk")
    path = os.path.join(args.outdir, f"{prefix}SAVE.DSK")
    if not os.path.exists(path):          # never overwrite saved games
        with open(path, "wb") as f:
            f.write(mkdsk.blank_rsdos())
        print(f"{path}: blank RS-DOS disk for saved games")
    return 0


if __name__ == "__main__":
    sys.exit(main())
