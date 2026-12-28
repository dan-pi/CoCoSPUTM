#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""SPUTM-CoCo sound converter (milestone M9).

Turns the sounds of Zak McKracken or Maniac Mansion into sound banks for the
CoCo 3's sound cartridges.

    gamesound.py ROOMDIR OUT.DAT [--report] [--ids LIST] [--split BYTES]

ROOMDIR holds the room files from `gameconv.py extract ... --keep-sounds`.

Each Amiga sound carries its own 68000 player code. v2a_recipes.py (a port
of ScummVM's Amiga v2 player) knows what every one of them does. The music
tracks (eight in Zak, two in Maniac Mansion) are converted: aymusic.py turns
each into a stream of AY-3-8913 register writes for the Tandy Speech/Sound
Cartridge, and fmmusic.py into YM2413 FM writes for the SuperSprite FM+.
Both go in the bank; the CoCo plays the one that fits the cartridge it finds.

The DOS version's PCjr resources (PCJR, mkgamedisks.py --pcjr) go in as they
are: music beside the converted versions, and each effect on its own.

SOUNDS.DAT layout (big-endian, for the 6809):
    "SN", version 2, rate (u16, not used), entry count (u8 = 120)
    120 entries of 4 bytes: offset (u24, from file start; 0 = no sound),
      kind (u8: 0 none, 2 music, 4 PCjr effect)
    the music and effects
A music entry points to 16 bytes: priority (u8), then offsets (u24) of the
AY stream, the FM stream, (unused), the SID stream and the PCjr resource; an
offset is 0 when there is no such version. A PCjr effect's entry points to
priority (u8) and the resource's offset (u24).
"""

import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aymusic  # noqa: E402
import fmmusic  # noqa: E402
import gameconv  # noqa: E402
import v2a_recipes  # noqa: E402

BANK_RATE = 5966             # the header's rate field
NUM_SOUNDS = 120
VERSION = 2
HEADER = 6 + NUM_SOUNDS * 4

KIND_NONE, KIND_MUSIC = 0, 2
KIND_PCJR_EFFECT = 4    # an effect as the DOS version's PCjr resource


class Stream:
    """A music stream (aymusic.py format); read byte by byte, so it may
    straddle blocks."""
    kind = KIND_MUSIC

    def __init__(self, data):
        self.code = bytearray(data)
        self.fixups = []


class Music:
    """A music entry: priority and where its AY, FM, SID and PCjr versions
    are (16 bytes: priority, then a u24 bank address each, 0 for none; the
    third address is unused). The PCjr one is the DOS version's own resource,
    played by the CoCo as it is (pcjr_player.asm: on the Speech/Sound
    Cartridge)."""
    kind = KIND_MUSIC

    def __init__(self, priority, ay, fm, sid=None, pcjr=None):
        self.code = bytearray(16)
        self.code[0] = priority
        self.fixups = [(at, v) for at, v in ((1, ay), (4, fm), (10, sid), (13, pcjr)) if v]
        self.parts = [v for v in (ay, fm, sid, pcjr) if v]


class PcjrEffect:
    """An effect: priority, then where the DOS version's PCjr resource is
    (u24), played by pcjr_player.asm on the Games Master Cartridge or the
    Speech/Sound Cartridge, one sound at a time as ScummVM's Player_V2."""
    kind = KIND_PCJR_EFFECT

    def __init__(self, priority, pcjr):
        self.code = bytearray(4)
        self.code[0] = priority
        self.fixups = [(1, pcjr)]
        self.parts = [pcjr]


# ---- The bank ----------------------------------------------------------------

def load_rooms(room_dir):
    """Every NN.LFL in the directory (Zak has rooms up to 59, Maniac Mansion 53)."""
    rooms = {}
    for r in range(100):
        path = os.path.join(room_dir, f"{r:02d}.LFL")
        if os.path.exists(path):
            with open(path, "rb") as f:
                rooms[r] = f.read()
    if 0 not in rooms:
        raise SystemExit(f"{room_dir}: no 00.LFL index")
    return rooms


def stray(spans, off):
    """True when `off` starts inside another resource (a stray index entry)."""
    for o, size, _kind, _rid in spans:
        if size and o < off < o + size:
            return True
    return False


def sound_resources(rooms):
    """Yield (sound id, room, offset, resource bytes) for every sound in the index."""
    table = gameconv.parse_index(rooms[0])["tables"]["sound"]
    spans = {}
    for sid in range(min(NUM_SOUNDS, table["count"])):
        room, off = table["room"][sid], table["offset"][sid]
        if room in gameconv.NO_ROOM or room not in rooms:
            continue
        data = rooms[room]
        if off + 10 > len(data):
            continue
        if room not in spans:
            spans[room] = gameconv.top_spans(data, gameconv.parse_index(rooms[0]), room)
        if stray(spans[room], off):
            yield sid, room, off, b""
            continue
        size = struct.unpack_from("<H", data, off)[0]
        yield sid, room, off, data[off:off + size]


WITH_FM = True     # --no-fm leaves the SuperSprite FM versions out (offset 0)
WITH_AY = True     # --no-ay leaves the AY-3-8913 versions out (offset 0)
PCJR = {}          # sound id -> the DOS version's PCjr resource (--pcjr)
PCJR_ROOM = {}     # and the room file each is in


def convert_sound(resource, sid=None):
    """Return (Music or PcjrEffect, how) for one sound, or (None, reason).
    PCJR[sid] is the DOS version's resource for it."""
    name, sound = v2a_recipes.identify(resource)
    if sound is None:
        return None, "no player recipe (broken index entry)"
    if name == "Music":
        ay, _frames, ay_desc = aymusic.convert_track(resource) if WITH_AY else (None, 0, "no AY version")
        fm, fm_desc = fmmusic.convert_track(resource) if WITH_FM else (None, "no FM version")
        pc = PCJR.get(sid) if WITH_AY else None
        pc_desc = f"PCjr version {len(pc)} bytes" if pc else "no PCjr version"
        return (Music(resource[4], Stream(ay) if ay is not None else None,
                      Stream(fm) if fm is not None else None, None,
                      Stream(pc) if pc else None),
                f"{ay_desc}; {fm_desc}; {pc_desc}")
    pc = PCJR.get(sid)
    if not pc:
        return None, f"{name}: no PCjr version"
    return PcjrEffect(resource[4], Stream(pc)), f"{name}: PCjr version {len(pc)} bytes"


def build(room_dir, ids=None, rooms=None):
    """Build a bank of every sound, or only the sound ids in `ids`."""
    rooms = rooms or load_rooms(room_dir)
    entries = [None] * NUM_SOUNDS
    report = {}
    done = {}
    scripts = []
    for sid, room, off, res in sound_resources(rooms):
        if ids is not None and sid not in ids:
            continue
        if len(res) < 10:
            report[sid] = "stray index entry"
            continue
        if (room, off) in done:
            entries[sid] = done[(room, off)]
            report[sid] = f"same as sound {done[(room, off)][1]}"
            continue
        s, how = convert_sound(res, sid)
        report[sid] = how
        if s is None:
            continue
        scripts.append(s)
        scripts += getattr(s, "parts", [])
        entries[sid] = (s, sid)
        done[(room, off)] = (s, sid)

    return assemble(entries, scripts), entries, report


def assemble(entries, scripts):
    """Lay out the entries' scripts and streams and write the bank.
    entries[sid] is (Script, ...) or None."""
    pos = HEADER
    for s in scripts:
        s.offset = pos
        pos += len(s.code)
    out = bytearray(pos)
    out[0:6] = b"SN" + bytes([VERSION]) + struct.pack(">H", BANK_RATE) + bytes([NUM_SOUNDS])
    for sid, e in enumerate(entries):
        if e:
            off = e[0].offset
            out[6 + sid * 4:10 + sid * 4] = bytes([off >> 16, (off >> 8) & 0xFF, off & 0xFF, e[0].kind])
    for s in scripts:
        for at, part in s.fixups:
            s.code[at:at + 3] = bytes([part.offset >> 16, (part.offset >> 8) & 0xFF, part.offset & 0xFF])
    for s in scripts:
        out[s.offset:s.offset + len(s.code)] = s.code
    return bytes(out)


def single_bank(rooms, sid):
    """A bank holding one sound as entry 0, or None: how the engine stores
    each sound on the game disks (mkgamedisks.py), loading it to play. The
    header has one entry, so offsets start right after it."""
    global HEADER
    _bank, entries, _report = build(None, {sid}, rooms)
    if not entries[sid]:
        return None
    script = entries[sid][0]
    scripts = [script] + getattr(script, "parts", [])
    saved = HEADER
    HEADER = 6 + 4
    try:
        bank = bytearray(assemble([entries[sid]], scripts))
    finally:
        HEADER = saved
    bank[5] = 1                       # one entry
    return bytes(bank)


def pcjr_bank(resource):
    """The same for a sound of the DOS version by itself, music or effect: a PCjr
    effect of the resource's own priority (the chip plays one sound at a time)."""
    global HEADER
    s = PcjrEffect(resource[4], Stream(resource))
    saved = HEADER
    HEADER = 6 + 4
    try:
        bank = bytearray(assemble([(s, 0)], [s] + s.parts))
    finally:
        HEADER = saved
    bank[5] = 1                       # one entry
    return bytes(bank)


def split_banks(args, rooms, ids):
    """Pack the sounds, in id order, into banks of at most args.split bytes."""
    _bank, entries, _report = build(args.room_dir, ids, rooms)
    wanted = [sid for sid, e in enumerate(entries) if e]
    stem, ext = os.path.splitext(args.out)
    parts, cur = [], []
    for sid in wanted:
        trial = cur + [sid]
        size = len(build(args.room_dir, set(trial), rooms)[0])
        if size > args.split and cur:
            parts.append(cur)
            cur = [sid]
        else:
            cur = trial
    if cur:
        parts.append(cur)
    for n, part in enumerate(parts):
        bank, entries, _ = build(args.room_dir, set(part), rooms)
        name = f"{stem}{chr(ord('A') + n)}{ext}"
        with open(name, "wb") as f:
            f.write(bank)
        print(f"{name}: {len(bank):,} bytes, sounds {part[0]}-{part[-1]} ({len(part)} ids)")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("room_dir")
    ap.add_argument("out")
    ap.add_argument("--report", action="store_true", help="say how each sound was converted")
    ap.add_argument("--ids", help="only these sound ids (comma-separated, ranges as 3-9)")
    ap.add_argument("--split", type=int, metavar="BYTES",
                    help="write several banks of at most BYTES each (OUT gets A, B, ... before .DAT)")
    ap.add_argument("--no-fm", action="store_true",
                    help="leave out the SuperSprite FM versions of the music (SUPERSPRITE_VM=0)")
    ap.add_argument("--no-ay", action="store_true",
                    help="leave out the AY-3-8913 versions of the music (SSC_MUSIC=0)")
    args = ap.parse_args()
    global WITH_FM, WITH_AY
    WITH_FM = not args.no_fm
    WITH_AY = not args.no_ay

    ids = None
    if args.ids:
        ids = set()
        for part in args.ids.split(","):
            a, _, b = part.partition("-")
            ids.update(range(int(a), int(b or a) + 1))
    rooms = load_rooms(args.room_dir)
    if args.split:
        return split_banks(args, rooms, ids)
    bank, entries, report = build(args.room_dir, ids, rooms)
    with open(args.out, "wb") as f:
        f.write(bank)

    have = sum(1 for e in entries if e)
    print(f"{args.out}: {len(bank):,} bytes, {have} sound ids")
    if args.report:
        for sid in sorted(report):
            print(f"  {sid:3d}  {report[sid]}")
    else:
        left = {}
        for sid, why in report.items():
            if not entries[sid] and not why.startswith("same"):
                left.setdefault(why, []).append(sid)
        for why, ids in left.items():
            print(f"  not in the bank ({why}): {', '.join(map(str, ids))}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
