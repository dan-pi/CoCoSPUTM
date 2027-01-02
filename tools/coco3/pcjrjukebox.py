#!/usr/bin/env python3
# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Build one Disk BASIC PCjr jukebox with albums from five games."""

import argparse
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import pcjrdemo  # noqa: E402
import pcjrsound  # noqa: E402


SOURCES = (
    ("Maniac Mansion", "v2", ("MUSIC: CHRIS GRIGG", "DAVID H. LAWRENCE")),
    ("Zak McKracken", "v2", ("MUSIC: MATTHEW KANE",)),
    ("Loom", "v3", ("TCHAIKOVSKY; TRANSCRIBED BY:", "SANGER, GARY HAMMOND",
                      "ARRANGED BY: HAYES, WARHOL,", "ERIC HAMMOND, SANGER")),
    ("Indy 3", "v3", ("TANDY/IBM MUSIC: HAYES, WARHOL", "ORIGINAL SCORE: JOHN WILLIAMS")),
    ("Monkey Island", "v4", ("MUSIC: MICHAEL LAND", "BARNEY JONES, ANDY NEWELL",
                              "PATRIC MUNDY")),
)


def source_tracks(label, version, path, min_secs):
    if version == "v2":
        sounds, hdr = pcjrsound.load_sounds(path), 4
    elif version == "v3":
        sounds, hdr = pcjrsound.load_sounds_v3(path), 4
    else:
        sounds, hdr = pcjrsound.load_sounds_v4(path), 6
    pcjrsound.HEADER = hdr
    tracks = []
    for sid in sorted(sounds):
        data = sounds[sid]
        if len(data) + 1 > pcjrdemo.TRACK_MAX:
            continue
        ticks, ok, _loop = pcjrsound.play(sounds, sid)
        secs = len(ticks) / pcjrsound.TICK_HZ
        if ok and secs >= min_secs:
            tracks.append((label, sid, hdr, secs, data))
    return tracks


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("out", help="one output DSK image")
    ap.add_argument("mm_dir")
    ap.add_argument("zak_dir")
    ap.add_argument("loom_dir")
    ap.add_argument("indy_dir")
    ap.add_argument("monkey_lec")
    ap.add_argument("--min", type=float, default=30.0,
                    help="shortest sound kept in seconds (default: 30)")
    a = ap.parse_args()
    paths = (a.mm_dir, a.zak_dir, a.loom_dir, a.indy_dir, a.monkey_lec)
    tracks = []
    seen = set()
    for (label, version, _credits), path in zip(SOURCES, paths):
        album = source_tracks(label, version, path, a.min)
        if not album:
            raise SystemExit(f"{label}: no PCjr music tracks of {a.min:g}s or longer")
        unique = [track for track in album if track[4] not in seen]
        seen.update(track[4] for track in unique)
        tracks.extend(unique)

    with tempfile.TemporaryDirectory() as tmp:
        files = [f"PJPLAY.BIN={pcjrdemo.PLAYER}"]
        album_entries = {label: [] for label, _version, _credits in SOURCES}
        for global_no, (album, sid, hdr, secs, data) in enumerate(tracks, 1):
            filename = f"T{global_no}.BIN"
            path = os.path.join(tmp, filename)
            with open(path, "wb") as f:
                f.write(pcjrdemo.decb(bytes([hdr]) + data, pcjrdemo.TRACK_AT))
            files.append(f"{filename}={path}")
            album_entries[album].append((global_no, sid, secs))

        pages = []
        for title, _version, credits in SOURCES:
            entries = album_entries[title]
            for start in range(0, len(entries), 6):
                pages.append((title, credits, entries[start:start + 6], start))

        first_page = {}
        page_lines = [1000 + index * 400 for index in range(len(pages))]
        lines = ["10 PCLEAR 1:CLEAR 200,&H1FFF:LOADM\"PJPLAY\":SH=0:LP=0:POKE&H44FD,0:POKE&H44FE,0",
                 "20 CLS:PRINT \"PCJR JUKEBOX\":PRINT"]
        for album_no, (title, _version, _credits) in enumerate(SOURCES, 1):
            lines.append(f'{20 + album_no * 10} PRINT "{album_no} {title.upper()}"')
            first_page[title] = next(page_lines[i] for i, page in enumerate(pages)
                                     if page[0] == title)
        lines += ["80 INPUT \"ALBUM 1-5, 0 QUITS\";G", "90 IF G=0 THEN END"]
        for album_no, (title, _version, _credits) in enumerate(SOURCES, 1):
            lines.append(f"{90 + album_no * 10} IF G={album_no} THEN GOTO {first_page[title]}")
        lines.append("160 GOTO 20")

        for page_index, (title, credits, entries, offset) in enumerate(pages):
            base = page_lines[page_index]
            page_id = page_index + 1
            lines += [f'{base} P={page_id}:CLS:PRINT "{title.upper()}"']
            cursor = base + 10
            for credit in credits:
                lines.append(f'{cursor} PRINT "{credit}"')
                cursor += 10
            lines.append(f'{cursor} PRINT "SHUFFLE ";SH;" LOOP ";LP')
            cursor += 10
            for local_no, (global_no, _sid, secs) in enumerate(entries, offset + 1):
                length = "LOOPS" if secs >= pcjrsound.MAX_TICKS / pcjrsound.TICK_HZ else f"{secs:.0f}S"
                lines.append(f'{cursor} PRINT "{global_no:02d} TRACK {local_no:02d} {length}"')
                cursor += 10
            next_page = page_lines[(page_index + 1) % len(pages)]
            prev_page = page_lines[(page_index - 1) % len(pages)]
            lines += [f'{cursor} PRINT "N/B PAGES S SHUFFLE R REPEAT"',
                      f'{cursor + 10} PRINT "A ALBUM Q QUIT"',
                      f'{cursor + 20} INPUT "TRACK LEFT #/COMMAND";C$',
                      f'{cursor + 30} IF C$="Q" THEN END',
                      f'{cursor + 40} IF C$="A" THEN GOTO 20',
                      f'{cursor + 50} IF C$="N" THEN GOTO {next_page}',
                      f'{cursor + 60} IF C$="B" THEN GOTO {prev_page}',
                      f'{cursor + 70} IF C$="S" THEN SH=1-SH:POKE&H44FD,SH:GOTO {base}',
                      f'{cursor + 80} IF C$="R" THEN LP=1-LP:POKE&H44FE,LP:GOTO {base}',
                      f'{cursor + 90} T=VAL(C$)',
                      f'{cursor + 100} IF T<{entries[0][0]} OR T>{entries[-1][0]} THEN GOTO {base}',
                      f'{cursor + 110} GOTO 20000']

        count = len(tracks)
        lines += ["20000 PRINT \"TRACK\";T;\" RIGHT NEXT LEFT BACK\"",
                  '20005 PRINT "P PAUSE S SHUFFLE R REPEAT"',
                  '20010 LOADM "T"+MID$(STR$(T),2):EXEC &H2000',
                  "20020 SH=PEEK(&H44FD):LP=PEEK(&H44FE):C=PEEK(&H44FF)",
                  "20030 IF C=4 THEN ON P GOTO " + ",".join(map(str, page_lines)),
                  "20040 IF C=1 THEN T=T+1:GOTO 20090",
                  "20050 IF C=2 THEN T=T-1:GOTO 20090",
                  "20060 IF LP=1 THEN GOTO 20000",
                  f"20070 IF SH=1 THEN T=INT(RND(1)*{count})+1:GOTO 20000",
                  f"20080 T=T+1:IF T>{count} THEN ON P GOTO " + ",".join(map(str, page_lines)),
                  f"20090 IF T<1 THEN T={count}",
                  f"20100 IF T>{count} THEN T=1",
                  "20110 GOTO 20000"]
        bas = os.path.join(tmp, "PLAY.BAS")
        with open(bas, "w") as f:
            f.write("\r".join(lines) + "\r")
        files.append(f"PLAY.BAS={bas}")
        os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
        subprocess.run([sys.executable, os.path.join(HERE, "mkdsk.py"),
                        "dsk", "--tracks", "80", a.out] + files, check=True)

    for album, sid, _hdr, secs, _data in tracks:
        print(f"{album}: sound {sid}, {secs:.0f} s")
    print(f"{a.out}: {len(tracks)} tracks in {len(SOURCES)} albums")


if __name__ == "__main__":
    main()
