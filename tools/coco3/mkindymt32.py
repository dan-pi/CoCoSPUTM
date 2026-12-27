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
game's own PCjr version of the sound does), one after another in one new
LFL, 88.LFL (XORed $FF as the game's are). The game's own files are left as
they are: the engine plays a track from 88.LFL only when it finds an MT-32,
and the game's AdLib or PCjr music otherwise. Written:
  OUT/88.LFL        the 12 tracks
  OUT/midi/NN.mid   each track as a standard MIDI file
Copy 88.LFL in with the EGA files; `make -f Makefile.coco3 m5lfldisks` puts
it on the disks.

  python3 mkindymt32.py CD32 EGADIR OUTDIR

CD32 is the port's archive as downloaded (Indy_Last_crusade_CD32.lha; this
needs the `lha` command: on Debian or Ubuntu, `sudo apt install lhasa`), the
CD image in it (indy_cd32.iso), or a directory with monkey2.000 and
monkey2.001. EGADIR has the EGA game's LFL files. tools/coco3/build_indy3.sh
does this and makes the disks.
The output is the game's data: for the player's own use, not to share.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import pcjrsound  # noqa: E402
import rolandsound  # noqa: E402

ROOM = 88
MUSIC = [29, 35, 38, 39, 40, 41, 42, 54, 66, 67, 69, 70]   # (diskio_coco.c)


def chunks(d, p, end):
    end = min(end, len(d))
    while p + 8 <= end:
        size = struct.unpack_from(">I", d, p + 4)[0]
        if size < 8:
            return
        yield d[p:p + 4], d[p + 8:p + size], p
        p += size


WANTED = ("monkey2.000", "monkey2.001")


def iso_files(path, names):
    """{name: contents} of the files so called, in any directory of an ISO 9660
    image (2,048 bytes a sector)."""
    out, seen = {}, set()
    with open(path, "rb") as f:
        def extent(at, size):
            f.seek(at * 2048)
            return f.read(size)
        volume = extent(16, 2048)
        if volume[1:6] != b"CD001":
            sys.exit(f"{path} is not a CD image")
        root = volume[156:190]
        todo = [(struct.unpack_from("<I", root, 2)[0], struct.unpack_from("<I", root, 10)[0])]
        while todo:
            at, size = todo.pop()
            if at in seen:
                continue
            seen.add(at)
            d = extent(at, size)
            p = 0
            while p < len(d):
                n = d[p]
                if not n:                          # (entries don't cross sectors)
                    p = (p // 2048 + 1) * 2048
                    continue
                where, length = struct.unpack_from("<I", d, p + 2)[0], struct.unpack_from("<I", d, p + 10)[0]
                name = d[p + 33:p + 33 + d[p + 32]]
                if d[p + 25] & 2:
                    if name not in (b"\0", b"\1"):
                        todo.append((where, length))
                else:
                    text = name.decode("latin1").split(";")[0].rstrip(".").lower()
                    if text in names:
                        out[text] = extent(where, length)
                p += n
    return out


def cd32_directory(source, scratch):
    """A directory with the port's two data files, taken out of its archive or
    CD image if that is what was given."""
    if os.path.isdir(source):
        return source
    if source.lower().endswith((".lha", ".lzh")):
        lha = shutil.which("lha") or shutil.which("lhasa")
        if not lha:
            sys.exit("no `lha` command to open the archive with: on Debian or Ubuntu,\n"
                     "  sudo apt install lhasa\nor unpack it yourself and give indy_cd32.iso")
        print("unpacking the CD image...", flush=True)
        # only the image: the rest is 200 MB of CD audio
        subprocess.run([lha, "xiqw=" + scratch, os.path.abspath(source), "*.iso"], check=True)
        images = [n for n in os.listdir(scratch) if n.lower().endswith(".iso")]
        if len(images) != 1:
            sys.exit(f"no CD image in {source}")
        source = os.path.join(scratch, images[0])
    files = iso_files(source, WANTED)
    if sorted(files) != sorted(WANTED):
        sys.exit(f"{source} has no {' and '.join(WANTED)}")
    for name, data in files.items():
        with open(os.path.join(scratch, name), "wb") as f:
            f.write(data)
    return scratch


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
    with tempfile.TemporaryDirectory() as scratch:
        tracks = cd32_tracks(cd32_directory(cd32, scratch))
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
    if sorted(tracks) != MUSIC:
        sys.exit(f"expected the tracks of sounds {MUSIC}, found {sorted(tracks)}")
    # one after another, in MUSIC's order: the engine counts along them
    room = bytearray()
    for sid, smf in sorted(tracks.items()):
        with open(os.path.join(out, "midi", f"{sid:02d}.mid"), "wb") as f:
            f.write(smf)
        ro = rolandsound.midi_to_ro(smf, sid in loops)
        room += struct.pack("<H", len(ro) + 6) + b"\x00\x00\xc8\x01" + ro
    with open(os.path.join(out, f"{ROOM}.LFL"), "wb") as f:
        f.write(bytes(b ^ 0xFF for b in room))
    print(f"{len(tracks)} MT-32 tracks (looping: {' '.join(map(str, sorted(loops)))}) in {ROOM}.LFL, {len(room)} bytes")


if __name__ == "__main__":
    main()
