#!/usr/bin/env python3
"""SPUTM-CoCo - MT-32 music for the Passport to Adventure sampler

The sampler has AdLib and PCjr music only. Every tune in it is one of the full
games', though, and those have Roland versions: Loom's and Monkey Island's in
LucasArts' Roland upgrades, Indy 3's in Darasco's CD32 port (mkindymt32.py).
This puts together the sampler's 17 tunes from them, for its boot disks:

  the sampler's sound            the Roland track
  1-8, 10  the staff's notes     Loom 33-40, 42 (Loom's AdLib number + 32, as
  13, 23, 25                     Loom 45, 55, 57       the full game has them)
  58, 116; 114; 130              Indy 3's 38; 69; 54
  69       9 s of Monkey         Monkey Island 160, from 68.8 s in, with the
           Island's title        instruments and volumes it has got to there
  129, 131-139                   extra: below

The sampler's Indy 3 has music only for its titles and travels, and its Monkey
Island a fanfare and a sting. With an MT-32 their rooms get music from the full
games (sound_coco.c: pass_room_tune). Monkey Island's:

  131  Monkey 151, the SCUMM Bar's: the bar and the pirate's story
  132  165, the voodoo lady's
  133  164, the street with the store: there, and the jail off it
  134  153, the town's other tune: the low street
  135  158, the lookout's: the dock, after the fanfare
  129  150, LeChuck's theme, as the pirate says his name

Indy 3's (whose own college is silent, so these are borrowed from later on):

  136  Indy 3's 66, where a fist fight may start: the gym
  137  40, Venice's: the college hall, the students' office, outside
  138  39, a quiet one: Indy's own office
  139  41, the catacombs' and the castle's: Henry's ransacked house

  python3 passroland.py LOOMDIR MONKEYDIR INDY3 [OUTDIR]

LOOMDIR has Loom's 00.LFL and 82.LFL to 85.LFL; MONKEYDIR Monkey Island's
000.LFL and DISK09.LEC; INDY3 is Darasco's port (as mkindymt32.py takes it) or
an 88.LFL made from it. The output is the games' data: for the player's own
use, not to share.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import os
import pathlib
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mkindymt32  # noqa: E402
import rolandsound  # noqa: E402
import v4data  # noqa: E402

NOTE_BYTES = 72                    # (sound_coco.c, with the orders below)
NOTES = [33, 34, 35, 36, 37, 38, 39, 40, 42]
TUNES = [13, 23, 25, 58, 69, 114, 116, 130, 131, 132, 133, 134, 135, 129, 136, 137, 138, 139]
LOOM = {13: 45, 23: 55, 25: 57}
INDY = {58: 38, 114: 69, 116: 38, 130: 54, 136: 66, 137: 40, 138: 39, 139: 41}
EXTRA = {131: 151, 132: 165, 133: 164, 134: 153, 135: 158, 129: 150}
TITLE, TITLE_AT, TITLE_SECS = 160, 68.8, 9.2
TICKS = 240                        # a second
# the patches Indy 3's tracks use, which iMUSE sets up: bends of 16 semitones
# and no reverb (mt32_player.asm's pass_patches; no other tune uses them)
INDY_PROGRAMS = {49, 50, 51, 56, 72, 88, 89, 92}
SHARED = {112}                     # in Loom's too: left as the factory has it (reverb)


def events(track):
    """[(tick, status, data)] of an RO track, and its end: (tick, 0 or $FF)."""
    out, p, run, now = [], 0, 0x90, 0
    while p < len(track):
        b = track[p]
        if b in (0, 0xFF) or (b == 0xF0 and not track[p + 1]):
            return out, now, 0xFF if b == 0xFF else 0
        if b in (0xF0, 0xF1):
            now += track[p + 1] + (256 if b == 0xF1 else 0)
            p += 2
        elif b & 0xF0 == 0xA0:                 # a marker
            p += 1
        else:
            if b & 0x80:
                run = b
                p += 1
            n = 1 if run & 0xF0 in (0xC0, 0xD0) else 2
            out.append((now, run, bytes(track[p:p + n])))
            p += n
    return out, now, 0


def track_of(evs, length, end):
    """The reverse, with running status."""
    out, now, run = bytearray(), 0, None

    def delay(n):
        while n > 0:
            d = min(n, 511)
            out.extend(bytes([0xF1, d - 256]) if d > 255 else bytes([0xF0, d]))
            n -= d
    for t, st, data in evs:
        delay(t - now)
        now = t
        if st != run:
            out.append(st)
            run = st
        out.extend(data)
    delay(length - now)
    return bytes(out) + bytes([end])


def excerpt(track, start, secs):
    """`secs` of a track from `start`: first each channel's program,
    controllers and bend as they are by then."""
    evs, _length, _end = events(track)
    a, b = round(start * TICKS), round((start + secs) * TICKS)
    state = {}
    for t, st, data in evs:
        kind = st & 0xF0
        if t < a and kind in (0xB0, 0xC0, 0xE0):
            state[kind == 0xB0, st, data[0] if kind == 0xB0 else 0] = data
    first = [(0, st, d) for (_c, st, _n), d in sorted(state.items(), key=lambda s: (s[0][1] & 15, s[0]))]
    on, body = set(), []
    for t, st, data in evs:
        if a <= t < b:
            kind = st & 0xF0
            if kind == 0x90 and data[1]:
                on.add((st & 15, data[0]))
            elif kind in (0x80, 0x90) and (st & 15, data[0]) not in on:
                continue                      # the end of a note from before
            body.append((t - a, st, data))
    return track_of(first + body, b - a, 0)


def up_a_channel(track):
    """iMUSE's parts are on channels 1 to 9; the MT-32's own are on 2 to 9.
    Instrument 90 becomes 89, its copy (mt32_player.asm's sx_patch89)."""
    evs, length, end = events(track)
    if any(st & 15 > 7 for _t, st, _d in evs):
        raise ValueError("a part that would not fit")
    return track_of([(t, st + 1, b"\x59" if st & 0xF0 == 0xC0 and d == b"\x5a" else d)
                     for t, st, d in evs], length, end)


def programs(track):
    return {d[0] for _t, st, d in events(track)[0] if st & 0xF0 == 0xC0}


def indy_tracks(path):
    """{sound: RO track} from the port or an 88.LFL."""
    p = pathlib.Path(path)
    lfl = p if p.name.lower() == "88.lfl" else next(
        (f for f in p.iterdir() if f.name.lower() == "88.lfl"), None) if p.is_dir() else None
    if lfl:
        room, at, out = bytes(b ^ 0xFF for b in lfl.read_bytes()), 0, {}
        for sound in mkindymt32.MUSIC:
            n = struct.unpack_from("<H", room, at)[0]
            if room[at + 4:at + 6] != b"\xc8\x01":
                raise ValueError(f"{lfl} is not mkindymt32.py's")
            out[sound] = room[at + 6:at + n]
            at += n
        return out
    with tempfile.TemporaryDirectory() as scratch:
        tracks = mkindymt32.cd32_tracks(mkindymt32.cd32_directory(str(path), scratch))
        return {s: rolandsound.midi_to_ro(smf, rolandsound.loops(smf)) for s, smf in tracks.items()}


def pass_tracks(loomdir, monkeydir, indy):
    """The boot disk entries: the notes' (NOTE_BYTES each), then TUNES, each
    track with the 0 in front that the player skips."""
    loom = rolandsound.load_roland(str(loomdir))
    missing = [n for n in NOTES + list(LOOM.values()) if n not in loom]
    if missing:
        raise ValueError(f"{loomdir}: no Roland sounds {missing} (Loom's 82.LFL to 85.LFL are needed)")
    game = v4data.Game(str(monkeydir))
    monkey = {n: game.resource("SO", n) for n in [TITLE, *EXTRA.values()]
              if n < len(game.index["SO"])}
    if len(monkey) != 1 + len(EXTRA) or any(not t or t[4:8] != b"RO\xc8\0" for t in monkey.values()):
        raise ValueError(f"{monkeydir}: no Roland music (Monkey Island's DISK09.LEC is needed)")
    indy = indy_tracks(indy)
    notes = bytearray()
    for n in NOTES:
        t = b"\0" + loom[n]
        if len(t) > NOTE_BYTES:
            raise ValueError(f"Loom's sound {n} is too long")
        notes += t.ljust(NOTE_BYTES, b"\0")
    out = {}
    for s in TUNES:
        out[s] = (loom[LOOM[s]] if s in LOOM else up_a_channel(indy[INDY[s]]) if s in INDY
                  else monkey[EXTRA[s]][8:] if s in EXTRA
                  else excerpt(monkey[TITLE][8:], TITLE_AT, TITLE_SECS))
        if s > 130:                    # (a room's: from the top again at its end)
            evs, length, _end = events(out[s])
            out[s] = track_of(evs, length, 0xFF)
        used = programs(out[s])
        if s in INDY and used - INDY_PROGRAMS - SHARED or s not in INDY and used & INDY_PROGRAMS:
            raise ValueError(f"tune {s} uses instruments {sorted(used)}, which are not set up for it")
    for n in NOTES:
        if programs(loom[n]) & INDY_PROGRAMS:
            raise ValueError(f"Loom's sound {n} uses an instrument set up for Indy 3's")
    return [bytes(notes)] + [b"\0" + out[s] for s in TUNES]


def main():
    if len(sys.argv) not in (4, 5):
        sys.exit(__doc__)
    try:
        entries = pass_tracks(*sys.argv[1:4])
    except (OSError, KeyError, ValueError) as exc:
        sys.exit(str(exc))
    for name, e in zip(["notes"] + TUNES, entries):
        secs = "" if name == "notes" else f", {events(e[1:])[1] / TICKS:.1f} s"
        print(f"{name}: {len(e)} bytes{secs}")
        if len(sys.argv) == 5:
            os.makedirs(sys.argv[4], exist_ok=True)
            pathlib.Path(sys.argv[4], f"{name}.ro").write_bytes(e)


if __name__ == "__main__":
    main()
