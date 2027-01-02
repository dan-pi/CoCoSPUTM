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
        packed = bytearray()
        for global_no, (album, sid, hdr, secs, data) in enumerate(tracks, 1):
            payload = bytes([hdr]) + data
            record = len(packed) // 128 + 1
            packed.extend(payload)
            packed.extend(b"\x00" * (-len(packed) % 128))
            album_entries[album].append((global_no, sid, secs, record, len(payload)))

        music_path = os.path.join(tmp, "MUSIC.DAT")
        with open(music_path, "wb") as f:
            f.write(packed)
        files.append(f"MUSIC.DAT={music_path}")

        count = len(tracks)
        lines = [f'10 PCLEAR 1:CLEAR 200,&H1FFF:LOADM"PJPLAY":DIM R({count}),L({count}),D({count}),A$(5),C1$(5),C2$(5),C3$(5),C4$(5),F(5),N(5):SH=0:LP=0:POKE&H44FD,0:POKE&H44FE,0',
                 '20 FOR I=1 TO 5:READ A$(I),C1$(I),C2$(I),C3$(I),C4$(I),F(I),N(I):NEXT I',
                 f'30 FOR I=1 TO {count}:READ R(I),L(I),D(I):NEXT I:OPEN "R",#1,"MUSIC.DAT",128:FIELD #1,128 AS A$',
                 '100 CLS:PRINT "PCJR JUKEBOX"',
                 '110 PRINT "1 MANIAC MANSION"',
                 '120 PRINT "2 ZAK MCKRACKEN"',
                 '130 PRINT "3 LOOM"',
                 '140 PRINT "4 INDY 3"',
                 '150 PRINT "5 MONKEY ISLAND"',
                 '160 INPUT "ALBUM 1-5, 0 QUITS";G',
                 '170 IF G=0 THEN END',
                 '180 IF G<1 OR G>5 THEN GOTO 100',
                 '190 P=0',
                 '200 CLS:PRINT A$(G)',
                 '210 IF C1$(G)<>"" THEN PRINT C1$(G)',
                 '220 IF C2$(G)<>"" THEN PRINT C2$(G)',
                 '230 IF C3$(G)<>"" THEN PRINT C3$(G)',
                 '240 IF C4$(G)<>"" THEN PRINT C4$(G)',
                 '250 PRINT "SHUFFLE";SH;"REPEAT";LP',
                 '260 S=F(G)+P*6:M=F(G)+N(G)-1',
                 '270 FOR T=S TO S+5',
                 '280 IF T>M THEN 330',
                 '290 IF D(T)=0 THEN PRINT T;" TRACK ";T-F(G)+1;" LOOPS":GOTO 320',
                 '300 PRINT T;" TRACK ";T-F(G)+1;D(T);"S"',
                 '320 NEXT T',
                 '330 PRINT "N/B PAGES S SHUFFLE R REPEAT"',
                 '340 PRINT "A ALBUM Q QUIT; ENTER LEFT #"',
                 '350 INPUT "COMMAND";C$',
                 '360 IF C$="Q" THEN END',
                 '370 IF C$="A" THEN GOTO 100',
                 '380 IF C$<>"N" THEN GOTO 390',
                 '381 P=P+1:IF F(G)+P*6>M THEN P=0',
                 '382 GOTO 200',
                 '390 IF C$<>"B" THEN GOTO 400',
                 '391 P=P-1:IF P<0 THEN P=INT((N(G)-1)/6)',
                 '392 GOTO 200',
                 '400 IF C$="S" THEN SH=1-SH:POKE&H44FD,SH:GOTO 200',
                 '410 IF C$="R" THEN LP=1-LP:POKE&H44FE,LP:GOTO 200',
                 '420 T=VAL(C$)',
                 '430 IF T<S OR T>S+5 OR T>M THEN GOTO 200',
                 '440 GOTO 500',
                 '500 G=1',
                 '510 IF T>=F(2) THEN G=2',
                 '520 IF T>=F(3) THEN G=3',
                 '530 IF T>=F(4) THEN G=4',
                 '540 IF T>=F(5) THEN G=5',
                 '550 PRINT A$(G);" TRACK ";T-F(G)+1',
                 '560 PRINT "RIGHT NEXT LEFT BACK P PAUSE"',
                 '570 PRINT "S SHUFFLE R REPEAT"',
                 '580 FOR K=0 TO INT((L(T)-1)/128)',
                 '590 GET #1,R(T)+K',
                 '600 FOR J=1 TO 128',
                 '610 IF K*128+J<=L(T) THEN POKE &H4FFF+K*128+J-1,ASC(MID$(A$,J,1))',
                 '620 NEXT J',
                 '630 NEXT K',
                 '640 EXEC &H2000',
                 '650 SH=PEEK(&H44FD):LP=PEEK(&H44FE):C=PEEK(&H44FF)',
                 '660 IF C=4 THEN GOTO 200',
                 '670 IF C=1 THEN T=T+1:GOTO 720',
                 '680 IF C=2 THEN T=T-1:GOTO 720',
                 '690 IF LP=1 THEN GOTO 500',
                 f'700 IF SH=1 THEN T=INT(RND(1)*{count})+1:GOTO 500',
                 f'710 T=T+1:IF T>{count} THEN GOTO 200',
                 f'720 IF T<1 THEN T={count}',
                 f'730 IF T>{count} THEN T=1',
                 '740 GOTO 500']

        first = 1
        for title, _version, credits in SOURCES:
            entries = album_entries[title]
            four = list(credits[:4]) + [""] * max(0, 4 - len(credits))
            lines.append(f'9000 DATA "{title.upper()}",' +
                         ",".join(f'"{credit}"' for credit in four) +
                         f",{first},{len(entries)}")
            first += len(entries)
        track_meta = {entry[0]: entry for entries in album_entries.values() for entry in entries}
        for index in range(1, count + 1):
            entry = track_meta[index]
            duration = 0 if entry[2] >= pcjrsound.MAX_TICKS / pcjrsound.TICK_HZ else round(entry[2])
            lines.append(f"{9000 + index * 10} DATA {entry[3]},{entry[4]},{duration}")
        lines.sort(key=lambda line: int(line.split(" ", 1)[0]))
        bas = os.path.join(tmp, "PLAY.BAS")
        with open(bas, "w") as f:
            f.write("\r".join(lines) + "\r")
        files.append(f"PLAY.BAS={bas}")
        os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
        subprocess.run([sys.executable, os.path.join(HERE, "mkdsk.py"),
                        "dsk", "--tracks", "40", "--sides", "1", a.out] + files, check=True)

    for album, sid, _hdr, secs, _data in tracks:
        print(f"{album}: sound {sid}, {secs:.0f} s")
    print(f"{a.out}: {len(tracks)} tracks in {len(SOURCES)} albums")


if __name__ == "__main__":
    main()
