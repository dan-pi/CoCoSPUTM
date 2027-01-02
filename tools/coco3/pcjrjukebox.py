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
import mkdsk  # noqa: E402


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
    ap.add_argument("--gmc-slot", type=int, choices=range(4), default=0,
                    help="startup GMC slot (0 probes, 1-3 select a Multi-Pak slot)")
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
        count = len(tracks)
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
        base_path = os.path.join(HERE, "..", "..", "build", "coco3", "pcjrdemo", "PLAYBASE.BIN")
        if not os.path.isfile(base_path):
            raise SystemExit("build PLAYBASE.BIN first with make -f Makefile.coco3 pcjrjukebox")
        segments, exec_addr = mkdsk.parse_decb_bin(open(base_path, "rb").read())

        # The ML binary carries album titles, credits, and the random-access
        # index. The music stream remains a separate file so a 64 KB CoCo 2
        # can load one song at a time.
        table_at = 0x4800
        album_table_size = len(SOURCES) * 12
        track_table_size = len(tracks) * 4
        strings_at = table_at + album_table_size + track_table_size
        table = bytearray()
        strings = bytearray()
        first = 1
        for title, _version, credits in SOURCES:
            entries = album_entries[title]
            text = [title.upper(), *credits[:4]]
            text += [""] * (5 - len(text))
            pointers = []
            for value in text:
                if value:
                    pointers.append(strings_at + len(strings))
                    strings.extend(value.encode("ascii") + b"\x00")
                else:
                    pointers.append(0)
            table += bytes((first, len(entries)))
            for pointer in pointers:
                table += pointer.to_bytes(2, "big")
            first += len(entries)
        track_meta = {entry[0]: entry for entries in album_entries.values() for entry in entries}
        for index in range(1, count + 1):
            entry = track_meta[index]
            table += entry[3].to_bytes(2, "big") + entry[4].to_bytes(2, "big")
        table += strings
        if len(table) > 0x4FFF - table_at:
            raise SystemExit("jukebox table overlaps the song buffer")
        segments.append((table_at - 1, bytes((a.gmc_slot,)) + table))
        mkdsk.check_overlaps(segments)
        binary = os.path.join(tmp, "JUKEBOX.BIN")
        with open(binary, "wb") as f:
            f.write(mkdsk.write_decb_bin(segments, exec_addr))
        # The ML reader seeks from granule zero, so allocate MUSIC.DAT first.
        files = [f"MUSIC.DAT={music_path}", f"JUKEBOX.BIN={binary}"]
        os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
        subprocess.run([sys.executable, os.path.join(HERE, "mkdsk.py"),
                        "dsk", "--tracks", "40", "--sides", "1", a.out] + files, check=True)

    for album, sid, _hdr, secs, _data in tracks:
        print(f"{album}: sound {sid}, {secs:.0f} s")
    print(f"{a.out}: {len(tracks)} tracks in {len(SOURCES)} albums")


if __name__ == "__main__":
    main()
