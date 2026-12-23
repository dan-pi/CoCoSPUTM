#!/usr/bin/env python3
"""The PC EGA Monkey Island's files (SCUMM v4: 000.LFL, DISKnn.LEC).

Reads the index and every resource, and splits each room into the pieces the
CoCo 3 port loads on their own (512K: no room fits the resource heap whole):
the core (header, boxes, palette, object code, entry and exit scripts), the
background picture, each object's image and each local script.

    v4data.py GAMEDIR            check the data and print the piece sizes

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import os
import struct
import sys

LEC_KEY = 0x69
KINDS = {"0S": "SC", "0N": "SO", "0C": "CO"}     # index block: resource tag


class DataError(ValueError):
    pass


def blocks(data, start=0, end=None):
    """(tag, start, size) of the blocks in data[start:end]: u32 size (header
    included), two letters. Every byte must belong to a block."""
    end = len(data) if end is None else end
    p = start
    while p < end:
        if p + 6 > end:
            raise DataError(f"block header at {p} runs past {end}")
        size = struct.unpack_from("<I", data, p)[0]
        if size < 6 or p + size > end:
            raise DataError(f"block at {p}: size {size}")
        yield data[p + 4:p + 6].decode("latin1"), p, size
        p += size


class Game:
    def __init__(self, path):
        names = {n.lower(): os.path.join(path, n) for n in os.listdir(path)}

        def read(name):
            if name not in names:
                raise DataError(f"{name.upper()} is missing")
            with open(names[name], "rb") as f:
                return f.read()

        self.rooms = {}          # room -> (disk number, LEC data, LF start, LF size)
        for disk in range(1, 100):      # (9 is the Roland upgrade's, if present)
            name = f"disk{disk:02d}.lec"
            if name not in names:
                continue
            lec = bytes(b ^ LEC_KEY for b in read(name))
            for tag, p, size in blocks(lec):
                if tag != "LE":
                    raise DataError(f"{name}: {tag} where LE belongs")
                for sub, q, n in blocks(lec, p + 6, p + size):
                    if sub == "LF":
                        self.rooms[struct.unpack_from("<H", lec, q + 6)[0]] = (disk, lec, q, n)
        if not self.rooms:
            raise DataError("no rooms: no DISKnn.LEC files?")

        self.index = {}          # tag -> [(room, offset) or None]
        self.objects = []        # (class bits u24, owner/state byte)
        index = read("000.lfl")
        for tag, p, size in blocks(index):
            if tag in KINDS:
                count = struct.unpack_from("<H", index, p + 6)[0]
                self.index[KINDS[tag]] = [struct.unpack_from("<BI", index, p + 8 + 5 * i)
                                          for i in range(count)]
            elif tag == "0O":
                count = struct.unpack_from("<H", index, p + 6)[0]
                self.objects = [(int.from_bytes(index[p + 8 + 4 * i:p + 11 + 4 * i], "little"),
                                 index[p + 11 + 4 * i]) for i in range(count)]

    def resource(self, tag, number):
        """A global script, sound or costume as its whole block, or None."""
        room, offset = self.index[tag][number]
        if room not in self.rooms:
            return None
        _disk, lec, p, size = self.rooms[room]
        base = p + 8                                 # (from the room's RO block)
        at = base + offset
        # (the upgrade's Roland tracks are blocks tagged RO, as a room is)
        tags = (b"SO", b"RO") if tag == "SO" else (tag.encode(),)
        if at + 6 > p + size or lec[at + 4:at + 6] not in tags:
            return None
        n = struct.unpack_from("<I", lec, at)[0]
        return lec[at:at + n] if 6 <= n and at + n <= p + size else None

    def picture_rooms(self):
        """The rooms that have a picture's RO block (the upgrade's hasn't)."""
        return sorted(r for r, (_d, lec, p, _n) in self.rooms.items()
                      if lec[p + 12:p + 14] == b"RO" and lec[p + 18:p + 20] == b"HD")

    def split_room(self, room):
        """{"core": bytes, "picture": bytes, "images": {object: bytes},
        "scripts": {number: bytes}}. The core is the RO block's other sub-blocks
        in their order."""
        _disk, lec, p, size = self.rooms[room]
        # (the RO block comes first; past it the sizes aren't to be trusted:
        # Monkey Island's room 10 holds a sound 256 bytes into the next one)
        tag, ro, n = next(blocks(lec, p + 8, p + size), ("", 0, 0))
        if tag != "RO":
            raise DataError(f"room {room}: {tag or 'nothing'} where RO belongs")
        out = {"core": bytearray(), "picture": b"", "images": {}, "scripts": {}}
        for tag, q, m in blocks(lec, ro + 6, ro + n):
            block = lec[q:q + m]
            if tag == "BM":
                out["picture"] = block
            elif tag == "OI":
                out["images"][struct.unpack_from("<H", block, 6)[0]] = block
            elif tag == "LS":
                out["scripts"][block[6]] = block
            else:
                out["core"] += block
        out["core"] = bytes(out["core"])
        return out


def report(path, out=sys.stdout):
    game = Game(path)
    largest = {"core": 0, "picture": 0, "image": 0, "script": 0}
    for room in game.picture_rooms():
        r = game.split_room(room)
        for key, sizes in (("core", [len(r["core"])]), ("picture", [len(r["picture"])]),
                           ("image", map(len, r["images"].values())),
                           ("script", map(len, r["scripts"].values()))):
            largest[key] = max([largest[key], *sizes])
    print(f"{len(game.picture_rooms())} rooms, {len(game.objects)} objects", file=out)
    print("largest room piece: " + ", ".join(f"{k} {v}" for k, v in largest.items()), file=out)
    for tag in ("SC", "CO", "SO"):
        got, bad = [], 0
        for number, (room, _offset) in enumerate(game.index[tag]):
            if not room:
                continue
            block = game.resource(tag, number)
            if block is None:
                bad += 1
            else:
                got.append(len(block))
        print(f"{tag}: {len(got)} read, {bad} not found, largest {max(got, default=0)}", file=out)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    report(sys.argv[1])
