#!/usr/bin/env python3
"""Tests for tools/coco3/zakconv.py using synthetic data.

No game data is needed: the test writes two small Amiga OFS disk images
holding made-up room files laid out like the real ones (index, room
resource at offset 0, costumes, scripts and sounds after it), points the
converter's known-good tables at them, and checks the result.
"""

import os
import random
import struct
import sys
import tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "coco3"))

import zakconv  # noqa: E402

failures = 0


def check(cond, message):
    global failures
    print(("ok   " if cond else "FAIL ") + message)
    if not cond:
        failures += 1


# ---- a minimal OFS writer ----------------------------------------------------

class OfsWriter:
    BLOCKS = 1760

    def __init__(self):
        self.img = bytearray(self.BLOCKS * 512)
        self.img[0:4] = b"DOS\x00"
        self.next_free = 882
        self._header(880, 1, "ZAK")            # root
        self.dirs = {"": 880}

    def _alloc(self):
        n = self.next_free
        self.next_free += 1
        return n

    def _put(self, n, off, fmt, *values):
        struct.pack_into(fmt, self.img, n * 512 + off, *values)

    def _header(self, n, sec_type, name):
        self._put(n, 0, ">I", 2)
        self._put(n, 4, ">I", n)
        self._put(n, 0x0C, ">I", 72)
        raw = name.encode()
        self.img[n * 512 + 0x1B0] = len(raw)
        self.img[n * 512 + 0x1B1:n * 512 + 0x1B1 + len(raw)] = raw
        self._put(n, 0x1FC, ">I", sec_type & 0xFFFFFFFF)

    def _link(self, parent, n, name):
        slot = parent * 512 + 0x18 + 4 * zakconv.Adf.hash_name(name)
        head = struct.unpack_from(">I", self.img, slot)[0]
        self._put(n, 0x1F0, ">I", head)          # chain behind any existing entry
        struct.pack_into(">I", self.img, slot, n)
        self._put(n, 0x1F4, ">I", parent)

    def mkdir(self, name):
        n = self._alloc()
        self._header(n, 2, name)
        self._link(880, n, name)
        self.dirs[name] = n

    def add_file(self, dirname, name, data):
        hdr = self._alloc()
        self._header(hdr, -3, name)
        self._link(self.dirs[dirname], hdr, name)
        self._put(hdr, 0x144, ">I", len(data))
        chunks = [data[i:i + 488] for i in range(0, len(data), 488)] or [b""]
        blocks = [self._alloc() for _ in chunks]
        self._put(hdr, 0x10, ">I", blocks[0])
        self._put(hdr, 8, ">I", len(blocks))
        for seq, (blk, chunk) in enumerate(zip(blocks, chunks), 1):
            self._put(blk, 0, ">I", 8)
            self._put(blk, 4, ">I", hdr)
            self._put(blk, 8, ">I", seq)
            self._put(blk, 12, ">I", len(chunk))
            nxt = blocks[seq] if seq < len(blocks) else 0
            self._put(blk, 16, ">I", nxt)
            self.img[blk * 512 + 24:blk * 512 + 24 + len(chunk)] = chunk


# ---- synthetic game data -----------------------------------------------------

def resource(rng, size):
    """A resource: u16 size (including itself) then random payload."""
    return struct.pack("<H", size) + bytes(rng.randrange(256) for _ in range(size - 2))


def make_game(rng):
    """Room files 1-6 (plain), plus an index. Returns (rooms, index, payloads)."""
    tables = {k: {"count": zakconv.NUM[k], "room": [0] * zakconv.NUM[k], "offset": [0] * zakconv.NUM[k]}
              for k in zakconv.RES_TYPES}
    rooms, payloads = {}, {}
    next_id = {"costume": 1, "script": 1, "sound": 1}
    for room in range(1, 7):
        data = bytearray(resource(rng, rng.randrange(300, 1500)))
        tables["room"]["room"][room] = 0x31 + room % 2
        # interleave costumes, scripts and sounds, as the real files do
        for kind in rng.sample(["costume", "script", "sound", "sound", "script", "costume", "sound"], 7):
            rid = next_id[kind]
            next_id[kind] += 1
            res = resource(rng, rng.randrange(20, 900))
            tables[kind]["room"][rid] = room
            tables[kind]["offset"][rid] = len(data)
            payloads[(kind, rid)] = res
            data += res
        rooms[room] = bytes(data)
    # two sound ids sharing one resource, as happens in the real index
    sid = next_id["sound"]
    tables["sound"]["room"][sid] = tables["sound"]["room"][1]
    tables["sound"]["offset"][sid] = tables["sound"]["offset"][1]
    # a stray entry pointing one byte into another sound (like sound 111 in
    # the real room 15) and an unused slot marked with room 255
    tables["sound"]["room"][sid + 1] = tables["sound"]["room"][2]
    tables["sound"]["offset"][sid + 1] = tables["sound"]["offset"][2] + 1
    tables["sound"]["room"][sid + 2] = 0xFF
    tables["sound"]["offset"][sid + 2] = 0xFFFF
    index = {"magic": 0x0A5A, "num_objects": zakconv.NUM_GAME_OBJECTS,
             "objects": bytes(rng.randrange(256) for _ in range(zakconv.NUM_GAME_OBJECTS)),
             "tables": tables}
    rooms[0] = zakconv.build_index(index)
    return rooms, index, payloads


def main():
    rng = random.Random(1986)
    rooms, index, payloads = make_game(rng)

    # Obfuscate, split across two disks, and register the checksums.
    obf = {r: zakconv.deobfuscate(d) for r, d in rooms.items()}
    disk1 = [0, 1, 2, 3]
    disk2 = [4, 5, 6]
    zakconv.DISK1_EN = [(r, len(obf[r]), zakconv.megasputm_checksum(obf[r])) for r in disk1]
    zakconv.DISK2_EN = [(r, len(obf[r]), zakconv.megasputm_checksum(obf[r])) for r in disk2]

    with tempfile.TemporaryDirectory() as tmp:
        paths = []
        for n, members in ((1, disk1), (2, disk2)):
            w = OfsWriter()
            w.mkdir("rooms")
            for r in members:
                w.add_file("rooms", f"{r:02d}.LFL", obf[r])
            path = os.path.join(tmp, f"zak{n}.adf")
            with open(path, "wb") as f:
                f.write(w.img)
            paths.append(path)

        # checksum routine against the setup tool's padding rule
        check(zakconv.megasputm_checksum(b"\xFF") == 0xFF00,
              "odd-length checksum pads with a raw zero byte")

        kept, _idx, _removed = zakconv.extract(paths, keep_sounds=True, log=lambda *_: None)
        check(kept == rooms, "extract with sounds kept returns the original plain files")

        out, orig_index, removed = zakconv.extract(paths, keep_sounds=False, log=lambda *_: None)
        new_index = zakconv.parse_index(out[0])
        sound_bytes = sum(len(p) for (k, _r), p in payloads.items() if k == "sound")
        check(sum(removed.values()) == sound_bytes, f"removed exactly the sound bytes ({sound_bytes})")
        check(all(r == 0 and o == 0 for r, o in zip(new_index["tables"]["sound"]["room"],
                                                    new_index["tables"]["sound"]["offset"])),
              "sound entries cleared in the index")

        intact = True
        for (kind, rid), payload in payloads.items():
            if kind == "sound":
                continue
            t = new_index["tables"][kind]
            room, off = t["room"][rid], t["offset"][rid]
            if out[room][off:off + len(payload)] != payload:
                intact = False
                print(f"     {kind} {rid} damaged")
        check(intact, "every costume and script is intact at its new offset")
        check(all(out[r][:len(rooms[r][:2])] == rooms[r][:2] for r in range(1, 7)),
              "room resources still at offset 0")
        check(new_index["objects"] == orig_index["objects"], "global objects unchanged")

        # A damaged file must be rejected.
        w = OfsWriter()
        w.mkdir("rooms")
        for r in disk2:
            data = bytearray(obf[r])
            if r == 6:
                data[10] ^= 0x01
            w.add_file("rooms", f"{r:02d}.LFL", bytes(data))
        with open(paths[1], "wb") as f:
            f.write(w.img)
        try:
            zakconv.extract(paths, log=lambda *_: None)
            check(False, "damaged file rejected")
        except zakconv.ConvertError as e:
            check("06.LFL checksum" in str(e), "damaged file rejected with its name")
        notes = []
        zakconv.extract(paths, log=notes.append, accept_mismatch={6})
        check(any("06.LFL" in n and "accepted" in n for n in notes),
              "--accept-mismatch lets a named room through with a warning")
        check(any("points inside" in n for n in notes), "nested sound entry reported as a note")

    count, _bins = zakconv.disks_needed([1_400_000 // 60] * 60)
    check(count == 4, f"1.4 MB of room files needs 4 disks (got {count})")

    print(f"{failures} failure(s)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
