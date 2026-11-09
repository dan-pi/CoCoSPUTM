#!/usr/bin/env python3
"""SPUTM-CoCo game disk packer (milestone M3).

Turns the room files from gameconv.py into a set of 40-track double-sided
CoCo disk images that the engine reads sector by sector, without Disk
BASIC:

    mkgamedisks.py GAMEDATA OUTDIR [--boot NAME=FILE ...] [--prefix ZAK]

GAMEDATA is gameconv.py's output folder (rooms/NN.LFL and manifest.json).
--boot files (the engine, as Disk BASIC binaries) go into a Disk BASIC file
system on the boot disk, so `LOADM"SPUTM":EXEC` starts the game.

Disk layout (JVC, 40 tracks, 2 sides, 18 sectors of 256 bytes):

  * boot disk (disk 1): side 0, tracks 0-34 hold the Disk BASIC file
    system; the raw area is side 0 tracks 35-39, then side 1 tracks 0-39
    (810 sectors, 207,360 bytes).
  * data disks (2, 3, ...): all of both sides is raw area, in track order:
    track 0 side 0, track 0 side 1, track 1 side 0, ... (1,440 sectors,
    368,640 bytes).

Raw sector 0 of every disk is its label:
    "SPUTM" (5 bytes), format version (1), game ('Z' Zak, 'M' Maniac
    Mansion), disk number (1-based), disk count, directory entry count
    (u8; boot disk only, 0 elsewhere), 6 bytes unused
The boot disk's directory follows from byte 16 of raw sector 0, one 8-byte
entry per room number 0-99 (room 0 is the index file):
    disk (u8, 0 = no such room), raw sector (u16), length (u24),
    checksum (u16: sum of the bytes, modulo 65536)
All numbers are big-endian. A room starts on a sector boundary and never
spans two disks. Rooms are packed in the order of the original Amiga disks,
so rooms that were together stay together.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import argparse
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gameconv  # noqa: E402
import mkdsk  # noqa: E402

SECTOR = mkdsk.SECTOR_SIZE
SECTORS = mkdsk.SECTORS
MAX_ROOMS = 100
ENTRY = struct.Struct(">BHBHH")       # disk, sector, length hi, length lo16, checksum
DIR_START = 16
DIR_SECTORS = -(-(DIR_START + MAX_ROOMS * ENTRY.size) // SECTOR)
FORMAT = 1
GAME_CODE = {"zak": b"Z", "mm": b"M"}
DECB_TRACKS = 35


def raw_tracks(boot):
    """(track, side) list of a disk's raw area, in order."""
    if boot:
        return [(t, 0) for t in range(DECB_TRACKS, mkdsk.TRACKS)] + [(t, 1) for t in range(mkdsk.TRACKS)]
    return [(t, s) for t in range(mkdsk.TRACKS) for s in range(mkdsk.SIDES)]


def raw_sector(boot, index):
    """(track, side, sector 1-18) of raw sector `index`."""
    track, side = raw_tracks(boot)[index // SECTORS]
    return track, side, index % SECTORS + 1


def capacity(boot):
    return len(raw_tracks(boot)) * SECTORS


def checksum(data):
    return sum(data) & 0xFFFF


def plan(rooms, order):
    """Place rooms on disks. Returns {room: (disk, first raw sector)} and the disk count."""
    placed = {}
    disk, used = 1, DIR_SECTORS
    for r in order:
        need = -(-len(rooms[r]) // SECTOR)
        cap = capacity(disk == 1)
        if need > capacity(False) - 1:
            raise ValueError(f"room {r} ({len(rooms[r])} bytes) is larger than a disk")
        if used + need > cap:
            disk += 1
            used = 1                     # sector 0 is the label
        placed[r] = (disk, used)
        used += need
    return placed, disk


def room_order(game, rooms):
    """Rooms in the order of the original disks (index first), then any others."""
    order = [0]
    for table in gameconv.GAMES[game]["disks"]:
        for r, _size, _check in table:
            if r in rooms and r not in order:
                order.append(r)
    order += sorted(r for r in rooms if r not in order)
    return order


def build(game, rooms, boot_files=()):
    """Return a list of disk images (bytes) and the placement."""
    order = room_order(game, rooms)
    placed, count = plan(rooms, order)
    disks = []
    for n in range(1, count + 1):
        d = mkdsk.Disk()
        boot = n == 1
        if boot:
            mkdsk.format_decb(d)
            for name, payload in boot_files:
                mkdsk.add_decb_file(d, name, payload)
        label = bytearray(SECTOR * (DIR_SECTORS if boot else 1))
        label[0:10] = b"SPUTM" + bytes([FORMAT]) + GAME_CODE[game] + bytes([n, count, MAX_ROOMS if boot else 0])
        if boot:
            for r in range(MAX_ROOMS):
                if r in placed:
                    disk, sec = placed[r]
                    length = len(rooms[r])
                    ENTRY.pack_into(label, DIR_START + r * ENTRY.size, disk, sec, length >> 16,
                                    length & 0xFFFF, checksum(rooms[r]))
        for i in range(len(label) // SECTOR):
            d.write_sector(*raw_sector(boot, i), label[i * SECTOR:(i + 1) * SECTOR])
        for r, (disk, sec) in placed.items():
            if disk != n:
                continue
            data = rooms[r]
            for i in range(0, len(data), SECTOR):
                d.write_sector(*raw_sector(boot, sec + i // SECTOR), data[i:i + SECTOR])
        disks.append(d.image())
    return disks, placed


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("gamedata")
    ap.add_argument("outdir")
    ap.add_argument("--boot", action="append", default=[], metavar="NAME=FILE",
                    help="a file for the boot disk's Disk BASIC file system")
    ap.add_argument("--prefix", help="disk image name prefix (default: the game, ZAK or MM)")
    args = ap.parse_args()

    with open(os.path.join(args.gamedata, "manifest.json")) as f:
        manifest = json.load(f)
    game = manifest.get("game", "zak")
    rooms = {}
    room_dir = os.path.join(args.gamedata, "rooms")
    for name in sorted(os.listdir(room_dir)):
        if name.upper().endswith(".LFL"):
            with open(os.path.join(room_dir, name), "rb") as f:
                rooms[int(name[:2])] = f.read()
    boot_files = []
    for spec in args.boot:
        name, _, path = spec.partition("=")
        with open(path, "rb") as f:
            boot_files.append((name, f.read()))

    disks, placed = build(game, rooms, boot_files)
    os.makedirs(args.outdir, exist_ok=True)
    prefix = args.prefix or game.upper()
    for n, image in enumerate(disks, 1):
        path = os.path.join(args.outdir, f"{prefix}{n}.DSK")
        with open(path, "wb") as f:
            f.write(image)
        on = [r for r, (d, _s) in placed.items() if d == n]
        size = sum(len(rooms[r]) for r in on)
        print(f"{path}: {len(on)} rooms, {size:,} bytes of {capacity(n == 1) * SECTOR:,}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
