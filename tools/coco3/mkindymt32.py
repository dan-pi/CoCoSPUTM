#!/usr/bin/env python3
"""SPUTM-CoCo - Indiana Jones and the Last Crusade's MT-32 music as LFL files

Credit: the MT-32 music is Darasco's. His 2026 homebrew Amiga CD32 port of
Indy 3 (https://eab.abime.net/showthread.php?t=124090) adds Roland MT-32
support; the original 1989 releases had none. This tool takes the tracks out
of that port once, so they need not be dug out of it again.

The CD32 port is SCUMM v5-format data (LECF/LFLF, monkey2.000 index and
monkey2.001 resources), not LFL. Its MT-32 sounds are 'ROL ' blocks: 'MT32',
then a standard MIDI file (format 2, 480 ppqn, iMUSE's SysEx $7D in it). Sound
ids are the EGA game's (29 35 38-42 54 66 67 69 70 are the music); the EGA
00.LFL has the same sounds as AdLib/PC-speaker data.

Here each track becomes a Roland resource in Loom's form (rolandsound.py:
size u16, 2 bytes, C8 01, the track; it stops at its end, or loops if the
game's own PCjr version of the sound does. The 01 tells it
from the game's own PCjr music, which is C8 00), packed into one new
LFL (88.LFL, XORed $FF as the game's are) and the EGA 00.LFL's sound table
patched to point at it, as Loom's Roland upgrade (82-85.LFL) does. Written:
  OUT/00.LFL        the EGA index with the 12 sounds repointed to room 88
  OUT/88.LFL        the 12 tracks
  OUT/midi/NN.mid   each track as a standard MIDI file
Copy 00.LFL and 88.LFL over the EGA files for the MT-32 game (the AdLib music
in the other LFLs is not touched); `make -f Makefile.coco3 m5lfldisks` puts them on the disks.

  python3 mkindymt32.py CD32DIR EGADIR OUTDIR

CD32DIR holds monkey2.000 and monkey2.001; EGADIR the EGA game's LFL files.
The output is the game's data: for the player's own use, not to share.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import pcjrsound  # noqa: E402
import rolandsound  # noqa: E402

ROOM = 88


def chunks(d, p, end):
    end = min(end, len(d))
    while p + 8 <= end:
        size = struct.unpack_from(">I", d, p + 4)[0]
        if size < 8:
            return
        yield d[p:p + 4], d[p + 8:p + size], p
        p += size


def cd32_tracks(cd32dir):
    """{sound id: standard MIDI file} for each SOUN with a ROL block."""
    with open(os.path.join(cd32dir, "monkey2.000"), "rb") as f:
        idx = {t: b for t, b, _ in chunks(f.read(), 0, 1 << 30)}
    with open(os.path.join(cd32dir, "monkey2.001"), "rb") as f:
        d = f.read()
    dsou = idx[b"DSOU"]
    n = struct.unpack_from("<H", dsou)[0]
    rooms = dsou[2:2 + n]
    offs = struct.unpack_from(f"<{n}I", dsou, 2 + n)
    loff = {}
    for t, b, _ in chunks(d, 8, struct.unpack_from(">I", d, 4)[0]):
        if t == b"LOFF":
            for i in range(b[0]):
                loff[b[1 + 5 * i]] = struct.unpack_from("<I", b, 2 + 5 * i)[0]
            break
    out = {}
    for sid in range(n):
        if rooms[sid] not in loff:
            continue
        for q in (loff[rooms[sid]] + offs[sid], loff[rooms[sid]] + 8 + offs[sid],
                  loff[rooms[sid]] + offs[sid] - 8):
            if d[q:q + 4] == b"SOUN":
                break
        else:
            continue
        size = struct.unpack_from(">I", d, q + 4)[0]
        for t, _, p in chunks(d, q + 8, q + size):
            if t == b"SOU ":
                end = p + struct.unpack_from(">I", d, p + 4)[0]
                for t2, b2, _ in chunks(d, p + 8, end):
                    if t2 == b"ROL " and b"MThd" in b2:
                        out[sid] = b2[b2.index(b"MThd"):]
    return out


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    cd32, ega, out = sys.argv[1:]
    tracks = cd32_tracks(cd32)
    if not tracks:
        sys.exit("no ROL tracks found in " + cd32)
    os.makedirs(os.path.join(out, "midi"), exist_ok=True)
    # a track loops if the game's own PCjr version of the sound does (the CD32
    # data has no loop marker of its own the RO format could use)
    pcjr = pcjrsound.load_sounds_v3(ega)
    loops = set()
    for sid in tracks:
        if sid in pcjr:
            ticks, _, at = pcjrsound.play(pcjr, sid)
            if at is not None or len(ticks) >= pcjrsound.MAX_TICKS:   # (still going: it loops)
                loops.add(sid)
    room, where = bytearray(), {}
    for sid, smf in sorted(tracks.items()):
        with open(os.path.join(out, "midi", f"{sid:02d}.mid"), "wb") as f:
            f.write(smf)
        ro = rolandsound.midi_to_ro(smf, sid in loops)
        where[sid] = len(room)
        room += struct.pack("<H", len(ro) + 6) + b"\x00\x00\xc8\x01" + ro
    with open(os.path.join(ega, "00.LFL"), "rb") as f:
        d = bytearray(b ^ 0xFF for b in f.read())
    n = struct.unpack_from("<H", d, 2)[0]
    p = 4 + 4 * n
    for t in range(4):
        c = d[p]
        if t == 3:
            for sid, off in where.items():
                if sid >= c:
                    sys.exit(f"sound {sid} is not in the EGA index")
                d[p + 1 + sid] = ROOM
                struct.pack_into("<H", d, p + 1 + c + 2 * sid, off)
        p += 1 + 3 * c
    for name, data in (("00.LFL", d), (f"{ROOM}.LFL", room)):
        with open(os.path.join(out, name), "wb") as f:
            f.write(bytes(b ^ 0xFF for b in data))
    print(f"{len(where)} MT-32 tracks (sounds {' '.join(map(str, where))}; looping: {' '.join(map(str, sorted(loops)))}) in {ROOM}.LFL,"
          f" {len(room)} bytes; 00.LFL patched")


if __name__ == "__main__":
    main()
