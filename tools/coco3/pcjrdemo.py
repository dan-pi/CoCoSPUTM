#!/usr/bin/env python3
"""SPUTM-CoCo - PCjr music demo disks from the SCUMM games' DOS demos

Takes the PCjr/Tandy sound resources out of a DOS demo (or full game) and
makes a Disk BASIC disk that plays them on the CoCo 3: on a Games Master
Cartridge if there is one, else on the Speech/Sound Cartridge (RUN"PLAY",
pick a track; any key stops it). The player is the one the engine uses
(pcjr_player.asm, with pjplay.asm: build/coco3/pcjrdemo/PJPLAY.BIN, made by
make -f Makefile.coco3 pcjrdemo). Tracks are the resources that play for
at least --min seconds in the Python player (pcjrsound.py).

  python3 pcjrdemo.py v2|v3|v4 PATH[,PATH...] TITLE OUT.DSK [--min 3]
    v2: Maniac Mansion / Zak McKracken (directory of 00.LFL ...)
    v3: Indiana Jones and the Last Crusade, Loom (directory)
    v4: The Secret of Monkey Island (its .LEC file)

The disks hold the game's data: for the player's own use, not to share.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import argparse
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import pcjrsound  # noqa: E402

TRACK_AT = 0x4FFF
TRACK_MAX = 0x8000 - TRACK_AT         # (CLEAR 200,&H1FFF: BASIC stays below;
                                      #  the player at $2000-$44FF)
PLAYER = os.path.join(HERE, "..", "..", "build", "coco3", "pcjrdemo", "PJPLAY.BIN")


def decb(data, at):
    """A Disk BASIC LOADM file: one segment, exec at its start."""
    return (bytes([0, len(data) >> 8, len(data) & 0xFF, at >> 8, at & 0xFF]) + data +
            bytes([0xFF, 0, 0, at >> 8, at & 0xFF]))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("version", choices=("v2", "v3", "v4"))
    ap.add_argument("path")
    ap.add_argument("title")
    ap.add_argument("out")
    ap.add_argument("--min", type=float, default=3.0, help="shortest track kept (seconds)")
    a = ap.parse_args()
    paths = a.path.split(",")                 # (several game disks: a,b,...)
    tracks = []
    seen = set()
    for d, path in enumerate(paths, 1):
        if a.version == "v2":
            sounds, hdr = pcjrsound.load_sounds(path), 4
        elif a.version == "v3":
            sounds, hdr = pcjrsound.load_sounds_v3(path), 4
        else:
            sounds, hdr = pcjrsound.load_sounds_v4(path), 6
        pcjrsound.HEADER = hdr
        for sid in sorted(sounds):
            data = sounds[sid]
            if data in seen or len(data) + 1 > TRACK_MAX:
                continue
            ticks, ok, _loop = pcjrsound.play(sounds, sid)
            secs = len(ticks) / pcjrsound.TICK_HZ
            if ok and secs >= a.min:
                seen.add(data)
                tracks.append((f"D{d} {sid}" if len(paths) > 1 else str(sid), secs, data))
    if not tracks:
        raise SystemExit("no PCjr tracks found")
    with tempfile.TemporaryDirectory() as tmp:
        files = [f"PJPLAY.BIN={PLAYER}"]
        lines = ["10 PCLEAR 1:CLEAR 200,&H1FFF:LOADM\"PJPLAY\"",
                 f"20 CLS:PRINT \"{a.title.upper()[:32]}\":PRINT \"PCJR MUSIC\":PRINT"]
        n = 30
        for k, (sid, secs, data) in enumerate(tracks, 1):
            path = os.path.join(tmp, f"T{k}.BIN")
            with open(path, "wb") as f:
                f.write(decb(bytes([hdr]) + data, TRACK_AT))
            files.append(f"T{k}.BIN={path}")
            length = "LOOPS" if secs >= pcjrsound.MAX_TICKS / pcjrsound.TICK_HZ else f"{secs:.0f}S"
            lines.append(f"{n} PRINT \"{k:2d} SOUND {sid:>5} {length}\"")
            n += 10
        lines += [f"{n} PRINT:INPUT \"TRACK (0 QUITS)\";T",
                  f"{n + 10} IF T<1 OR T>{len(tracks)} THEN END",
                  f"{n + 20} PRINT \"PLAYING - ANY KEY STOPS\"",
                  f"{n + 30} LOADM \"T\"+MID$(STR$(T),2):EXEC &H2000:GOTO 20"]
        bas = os.path.join(tmp, "PLAY.BAS")
        with open(bas, "w") as f:
            f.write("\r".join(lines) + "\r")
        files.append(f"PLAY.BAS={bas}")
        subprocess.run([sys.executable, os.path.join(HERE, "mkdsk.py"), "dsk", a.out] + files,
                       check=True)
    for k, (sid, secs, data) in enumerate(tracks, 1):
        print(f"  T{k}: sound {sid}, {secs:.0f} s, {len(data)} bytes")
    print(f"{a.out}: {len(tracks)} tracks")


if __name__ == "__main__":
    main()
