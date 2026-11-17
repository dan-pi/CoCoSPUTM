#!/usr/bin/env python3
"""SPUTM-CoCo - read the C64 versions of Zak McKracken and Maniac Mansion

The C64 releases (SCUMM v1) keep their data on two disk sides in raw
sectors, not CBM DOS files. This follows ScummVM's ScummDiskImage
(engines/scumm/file.cpp): disk 1 starts with the index (signature
$0A31): object flags, then for each room its disk, sector and track, then
the room, offset pairs of every costume, script and sound. A room's file is
its resources one after another, each led by its length (little-endian,
counting itself).

Only the sound resources are used here (for the xSID music, sidmusic.py).

  python3 c64data.py DISK1.d64 DISK2.d64 [--list]

The disk images are the player's own; nothing from them goes into the
repository.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import argparse
import sys

# (rooms, costumes, scripts, sounds, global objects, resources per room file)
GAMES = {
    "mm": dict(objects=256, rooms=55, costumes=25, scripts=160, sounds=70, per_file=[
        0, 11, 1, 3, 9, 12, 1, 13, 10, 6, 4, 1, 7, 1, 1, 2, 7, 8, 19, 9,
        6, 9, 2, 6, 8, 4, 16, 8, 3, 3, 12, 12, 2, 8, 1, 1, 2, 1, 9, 1,
        3, 7, 3, 3, 13, 5, 4, 3, 1, 1, 3, 10, 1, 0, 0]),
    "zak": dict(objects=775, rooms=59, costumes=38, scripts=155, sounds=127, per_file=[
        0, 29, 12, 14, 13, 4, 4, 10, 7, 4, 14, 19, 5, 4, 7, 6, 11, 9, 4, 4,
        1, 3, 3, 5, 1, 9, 4, 10, 13, 6, 7, 10, 2, 6, 1, 11, 2, 5, 7, 1,
        7, 1, 4, 2, 8, 6, 6, 6, 4, 13, 3, 1, 2, 1, 2, 1, 10, 1, 1]),
}

# first sector of each track (1-35) on a 1541 disk: 21, 19, 18 then 17
SECTOR_OFFSET = [0, 0, 21, 42, 63, 84, 105, 126, 147, 168, 189, 210, 231, 252, 273, 294, 315,
                 336, 357, 376, 395, 414, 433, 452, 471, 490, 508, 526, 544, 562, 580, 598,
                 615, 632, 649, 666]


class C64Game:
    def __init__(self, disk1, disk2):
        self.disks = {1: open(disk1, "rb").read(), 2: open(disk2, "rb").read()}
        if self.disks[1][:2] != b"\x31\x0a":
            raise SystemExit(f"{disk1}: not disk 1 of a C64 SCUMM game (no $0A31 signature)")
        if self.disks[2][:2] != b"\x32\x01":
            raise SystemExit(f"{disk2}: not disk 2 (no $0132 signature)")
        self.game = self._which()
        self._read_index()

    def _which(self):
        # the index is longer for Zak (775 objects): its room disk bytes,
        # read in Maniac Mansion's place, aren't all 1 or 2
        d = self.disks[1]
        mm_disks = d[2 + 256:2 + 256 + 55]
        return "mm" if all(b in (0x31, 0x32) for b in mm_disks[1:53]) else "zak"

    def _read_index(self):
        g = GAMES[self.game]
        d = self.disks[1]
        p = 2 + g["objects"]
        # each room's disk: '1' or '2' (ASCII), 0 for none
        self.room_disk = [b - 0x30 if b in (0x31, 0x32) else 0 for b in d[p:p + g["rooms"]]]
        p += g["rooms"]
        self.room_sector, self.room_track = [], []
        for _ in range(g["rooms"]):
            self.room_sector.append(d[p])
            self.room_track.append(d[p + 1])
            p += 2

        def table(n):
            nonlocal p
            rooms = list(d[p:p + n])
            p += n
            offs = [d[p + 2 * i] | d[p + 2 * i + 1] << 8 for i in range(n)]
            p += 2 * n
            return list(zip(rooms, offs))
        self.costumes = table(g["costumes"])
        self.scripts = table(g["scripts"])
        self.sounds = table(g["sounds"])

    def room_file(self, room):
        """A room's file: its resources one after another (each led by its
        length), as ScummVM's extractResource gives it (before XOR)."""
        g = GAMES[self.game]
        disk = self.disks[self.room_disk[room]]
        p = (SECTOR_OFFSET[self.room_track[room]] + self.room_sector[room]) * 256
        out = bytearray()
        for _ in range(g["per_file"][room]):
            while True:
                n = disk[p] | disk[p + 1] << 8
                if n != 0xFFFF:
                    break
                p += 2
            out += disk[p:p + n]
            p += n
        return bytes(out)

    def sound(self, sid):
        """Sound resource `sid` (with its 2-byte length), or None."""
        room, off = self.sounds[sid]
        if room == 0 or not self.room_disk[room]:
            return None
        f = self.room_file(room)
        if off + 2 > len(f):
            return None
        n = f[off] | f[off + 1] << 8
        return f[off:off + n]


def cbm_file(disk, name):
    """A file from a disk side's CBM DOS directory (side A holds the
    engine as an ordinary file: MM1 for Maniac Mansion, AA for Zak), with
    its 2-byte load address."""
    def sector(t, s):
        p = (SECTOR_OFFSET[t] + s) * 256
        return disk[p:p + 256]
    want = name.encode("ascii")
    t, s = 18, 1
    seen = set()
    while t and (t, s) not in seen:
        seen.add((t, s))
        d = sector(t, s)
        for e in range(8):
            ent = d[e * 32:e * 32 + 32]
            if ent[2] & 0x07 == 2 and ent[5:21].rstrip(b"\xa0") == want:
                out = bytearray()
                ft, fs = ent[3], ent[4]
                while ft:
                    blk = sector(ft, fs)
                    ft, fs = blk[0], blk[1]
                    out += blk[2:] if ft else blk[2:fs + 1]
                return bytes(out)
        t, s = d[0], d[1]
    raise SystemExit(f"no file {name} in the disk's directory")


BLOB_SOUNDS = 128
BLOB_PAD = 32           # zeros after each sound: the driver reads a little past some


def blob(game):
    """Every sound for the CoCo's driver (src/platform/coco3/sid_glue.asm):
    BLOB_SOUNDS big-endian offsets (0 = none), then each sound as the game
    loads it, BLOB_PAD zeros after each."""
    out = bytearray(2 * BLOB_SOUNDS)
    for i in range(min(len(game.sounds), BLOB_SOUNDS)):
        s = game.sound(i)
        if not s:
            continue
        out[2 * i:2 * i + 2] = len(out).to_bytes(2, "big")
        out += s + bytes(BLOB_PAD)
    return bytes(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("disk1")
    ap.add_argument("disk2")
    ap.add_argument("--list", action="store_true", help="list the sound resources")
    ap.add_argument("--blob", metavar="FILE", help="write the sound blob for the CoCo's driver")
    a = ap.parse_args()
    g = C64Game(a.disk1, a.disk2)
    total = 0
    for i in range(len(g.sounds)):
        s = g.sound(i)
        if s:
            total += len(s)
            if a.list:
                print(f"sound {i:3d}: room {g.sounds[i][0]:2d} +{g.sounds[i][1]:5d}  {len(s):5d} bytes  "
                      + s[2:10].hex())
    if a.blob:
        with open(a.blob, "wb") as f:
            f.write(blob(g))
    print(f"{g.game}: {sum(1 for i in range(len(g.sounds)) if g.sound(i))} sounds, {total} bytes")


if __name__ == "__main__":
    sys.exit(main())
