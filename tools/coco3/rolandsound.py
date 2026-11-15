#!/usr/bin/env python3
"""SPUTM-CoCo - Loom's Roland MT-32 music, for a CoCo MIDI cartridge

Loom's Roland upgrade disk (82-85.LFL) holds the MT-32 versions of its
music, sounds 33-64. ScummVM plays them with MidiParser_RO; each resource
is size u16, 2 bytes, C8 00, then the track:
  F0 n / F1 n   a delay of n / 256 + n ticks (120 a quarter at 500000 us:
                4 ticks every 1/60 s)
  Ax            a marker (no data)
  8x 9x Bx Ex   MIDI, two data bytes;  Cx Dx  one
  FF            the end: it loops;  00  the end: it stops
The 6809 player (mt32_player.asm) sends the MIDI events as they are, through
the MIDI Maestro's 6850 ACIA ($FF6E/$FF6F, 31250 baud), with running status;
Player below is the reference, frame by frame.

  python3 rolandsound.py DIR                  (Loom with the upgrade's rooms)
  python3 rolandsound.py --disk DIR OUT.DSK   (OUT-1.DSK, -2 ...: make mt32demo first)

The disks hold the game's data: for the player's own use, not to share.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import pcjrsound  # noqa: E402

TICKS_PER_FRAME = 4
HEADER = 1                 # one byte: 1 if the track loops (its FF), for the menu


def load_roland(gamedir):
    """{sound id: track} for Loom with its Roland upgrade's rooms."""
    out = {}
    for sid, r in pcjrsound.load_sounds_v3(gamedir).items():
        if len(r) > 8 and r[4:6] == b"\xc8\x00":
            out[sid] = r[6:]
    return out


class Player:
    """What the 6809 player does: the MIDI bytes sent each frame."""

    def __init__(self, track):
        self.t = track
        self.pos = 0
        self.rem = 0
        self.run = None
        self.irun = 0x90
        self.done = False
        self.loops = False
        self.on = set()            # MIDI channels used (for the notes-off)

    def send(self, out, ev):
        if ev[0] != self.run:
            out.append(ev[0])
            self.run = ev[0]
        out.extend(ev[1:])

    def frame(self):
        out = []
        if self.done:
            return out
        self.rem -= TICKS_PER_FRAME
        t = self.t
        while self.rem <= 0:
            if self.pos >= len(t):             # (the resource's end: as 00)
                self.notes_off(out)
                self.done = True
                return out
            b = t[self.pos]
            self.pos += 1
            if b in (0xF0, 0xF1):
                self.rem += t[self.pos] + (256 if b == 0xF1 else 0)
                self.pos += 1
            elif b == 0xFF or b == 0:
                self.notes_off(out)
                if b == 0:
                    self.done = True
                    return out
                self.loops = True
                self.pos = 0
            elif b & 0xF0 == 0xA0:
                pass
            else:
                if b & 0x80:
                    self.irun = b
                else:                          # running status in the track
                    self.pos -= 1
                    b = self.irun
                n = 1 if b & 0xF0 in (0xC0, 0xD0) else 2
                self.send(out, bytes([b]) + t[self.pos:self.pos + n])
                self.on.add(b & 15)
                self.pos += n
        return out

    def notes_off(self, out):
        for ch in sorted(self.on):
            self.send(out, bytes([0xB0 | ch, 0x7B, 0]))


TRACK_BLK = 0x00                     # the tracks' home: blocks $00 on (512K)
PART = 0x4000                        # loaded in 16K parts at $4000
PLAYER = os.path.join(HERE, "..", "..", "build", "coco3", "pcjrdemo", "MTPLAY.BIN")


DISK_ROOM = 150 * 1024          # (a Disk BASIC disk: 68 granules of 2304)
MIN_SECS = 5


def make_disks(gamedir, title, out):
    """The tracks of MIN_SECS or more, on as many disks as they need
    (OUT-1.DSK, OUT-2.DSK, ...)."""
    tracks = []
    for sid, tr in sorted(load_roland(gamedir).items()):
        p, n = Player(tr), 0
        while not p.done and not p.loops and n < 60 * 900:
            p.frame()
            n += 1
        if n >= 60 * MIN_SECS or p.loops:
            tracks.append((sid, n / 60, p.loops, tr))
    disks, cur, room = [], [], 0
    for t in sorted(tracks, key=lambda t: -len(t[3])):
        need = 2304 * (len(t[3]) // PART + 1) + len(t[3])
        for d in disks:
            if d[1] >= need:
                d[0].append(t)
                d[1] -= need
                break
        else:
            disks.append([[t], DISK_ROOM - need])
    base = out[:-4] if out.upper().endswith(".DSK") else out
    for k, (ts, _left) in enumerate(disks, 1):
        name = f"{base}-{k}.DSK"
        print(f"{name}:")
        make_disk(sorted(ts), f"{title} {k}/{len(disks)}", name)


def make_disk(tracks, title, out):
    """A Disk BASIC disk that plays the tracks on an MT-32 through a MIDI
    Maestro (RUN"PLAY"). Each track is loaded in 16K parts at $4000 and
    copied up to blocks $00 on (EXEC &H2003), then played from there
    (POKE &H2007-8 its length, EXEC &H2000): any length, on a 512K CoCo 3."""
    with tempfile.TemporaryDirectory() as tmp:
        files = [f"MTPLAY.BIN={PLAYER}"]
        lines = ["10 PCLEAR 1:CLEAR 200,&H1FFF:LOADM\"MTPLAY\"",
                 f"20 CLS:PRINT \"{title.upper()[:32]}\":PRINT \"ROLAND MT-32 (MIDI MAESTRO)\":PRINT"]
        n = 30
        names = []
        for k, (sid, secs, loops, tr) in enumerate(tracks, 1):
            data = bytes([1 if loops else 0]) + tr
            parts = [data[i:i + PART] for i in range(0, len(data), PART)]
            for j, part in enumerate(parts):
                name = f"T{k}{chr(65 + j)}"
                path = os.path.join(tmp, name + ".BIN")
                with open(path, "wb") as f:
                    f.write(bytes([0, len(part) >> 8, len(part) & 0xFF, 0x40, 0]) + part +
                            bytes([0xFF, 0, 0, 0x20, 0x03]))
                files.append(f"{name}.BIN={path}")
            names.append(f"{len(parts)},{len(data)}")
            length = "LOOPS" if loops else f"{secs:.0f}S"
            lines.append(f"{n} PRINT \"{k:2d} SOUND {sid:3d} {length}\"")
            n += 10
        np = ",".join(str(x) for x in names)
        lines += [f"{n} PRINT:INPUT \"TRACK (0 QUITS)\";T",
                  f"{n + 10} IF T<1 OR T>{len(tracks)} THEN END",
                  f"{n + 20} PRINT \"LOADING\":RESTORE:FOR I=1 TO T:READ P,L:NEXT",
                  f"{n + 30} FOR J=0 TO P-1:POKE &H2006,J*2:LOADM \"T\"+MID$(STR$(T),2)+CHR$(65+J):EXEC &H2003:NEXT",
                  f"{n + 40} POKE &H2007,INT(L/256):POKE &H2008,L-256*INT(L/256)",
                  f"{n + 45} PRINT \"PLAYING - ANY KEY STOPS\":EXEC &H2000:GOTO 20",
                  f"{n + 50} DATA {np}"]
        bas = os.path.join(tmp, "PLAY.BAS")
        with open(bas, "w") as f:
            f.write("\r".join(lines) + "\r")
        files.append(f"PLAY.BAS={bas}")
        subprocess.run([sys.executable, os.path.join(HERE, "mkdsk.py"), "dsk", out] + files,
                       check=True)
    for k, (sid, secs, loops, tr) in enumerate(tracks, 1):
        print(f"  T{k}: sound {sid}, {'loops' if loops else f'{secs:.0f} s'}, {len(tr)} bytes")


def main():
    if len(sys.argv) == 4 and sys.argv[1] == "--disk":
        make_disks(sys.argv[2], "Loom", sys.argv[3])
        return
    if len(sys.argv) != 2:
        raise SystemExit(__doc__.split("\n\n")[-3])
    for sid, tr in sorted(load_roland(sys.argv[1]).items()):
        p, n, tot, peak = Player(tr), 0, 0, 0
        while not p.done and not p.loops and n < 60 * 900:
            f = p.frame()
            n += 1
            tot += len(f)
            peak = max(peak, len(f))
        print(f"sound {sid}: {len(tr)} bytes, {'loops' if p.loops else f'{n / 60:.0f} s'}, "
              f"{tot / max(1, n):.1f} MIDI bytes a frame, at most {peak}")


if __name__ == "__main__":
    main()
