#!/usr/bin/env python3
"""SPUTM-CoCo - Loom's Roland MT-32 music, for a CoCo MIDI cartridge

Loom's Roland upgrade disk (82-85.LFL) holds the MT-32 versions of its
music, sounds 33-64. ScummVM plays them with MidiParser_RO; each resource
is size u16, 2 bytes, C8 00, then the track:
  F0 n / F1 n   a delay of n / 256 + n ticks (120 a quarter at 500000 us:
                4 ticks every 1/60 s)
  Ax            a marker (no data)
  8x 9x Bx Ex   MIDI, two data bytes;  Cx Dx  one
  FF            the end: it loops;  00, or F0 00, the end: it stops
The 6809 player (mt32_player.asm) sends the MIDI events as they are, through
the MIDI Maestro's 6850 ACIA ($FF6E/$FF6F, 31250 baud), with running status;
Player below is the reference, frame by frame.

  python3 rolandsound.py DIR                  (Loom with the upgrade's rooms)
  python3 rolandsound.py FILE.001             (a v5 game's ROL tracks: the CD32 Indy 3)
  python3 rolandsound.py DISK09.LEC           (Monkey Island's Roland upgrade)
  python3 rolandsound.py --disk DIR|FILE OUT.DSK [TITLE]   (OUT-1.DSK, -2 ...: make mt32demo first)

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


def load_roland(gamedir, flag=0):
    """{sound id: track} for Loom with its Roland upgrade's rooms. A Roland
    resource is size u16, 2 bytes, C8, flag, the track: flag 0 as Loom's
    upgrade has it, 1 as mkindymt32.py writes Indy 3's (whose own PCjr music,
    priority 200 and restartable 0, would pass for flag 0)."""
    out = {}
    for sid, r in pcjrsound.load_sounds_v3(gamedir).items():
        if len(r) > 8 and r[4:6] == bytes([0xC8, flag]):
            out[sid] = r[6:]
    return out


def midi_to_ro(smf, loop=False):
    """A standard MIDI file (one track) in MidiParser_RO's form: its events
    as they are, the time between them as F0/F1 delays (240 a second, as the
    RO tracks run); meta events and of iMUSE's own SysEx ($7D), a part's
    set-up becomes its volume and pan (the player's own set-up does the rest:
    mt32_player.asm, MT32_IMUSE) and the others are left out. It ends
    with 00 (stop), or with FF (play again from the start) after the delay to
    the file's end if loop."""
    fmt, ntr, div = struct.unpack_from(">HHH", smf, smf.index(b"MThd") + 8)
    t = smf.index(b"MTrk")
    tr = smf[t + 8:t + 8 + struct.unpack_from(">I", smf, t + 4)[0]]
    out, i, run, tempo, now, sent = bytearray(), 0, 0, 500000, 0.0, 0

    def vlq():
        nonlocal i
        v = 0
        while True:
            b = tr[i]
            i += 1
            v = (v << 7) | (b & 0x7F)
            if b < 0x80:
                return v
    while i < len(tr):
        now += vlq() * tempo / div / 1e6
        st = tr[i]
        if st & 0x80:
            i += 1
        else:
            st = run
        if st == 0xFF:
            ty = tr[i]
            i += 1
            n = vlq()
            if ty == 0x51:
                tempo = int.from_bytes(tr[i:i + 3], "big")
            i += n
            if ty == 0x2F:
                break
            continue
        if st in (0xF0, 0xF7):
            n = vlq()
            msg = tr[i:i + n]
            i += n
            if msg[:2] == b"\x7D\0":       # iMUSE sets up a part: its volume and place
                part = [msg[k] << 4 | msg[k + 1] for k in range(3, len(msg) - 2, 2)]
                if part[0] != 1 or part[4] or part[5]:
                    raise ValueError("a part with reverb, a transposition or a detune")
                pan = part[3] - 256 if part[3] > 127 else part[3]
                c = 0xB0 | msg[2] & 15
                out += bytes([c, 7, part[2], c, 10, max(0, min(127, 64 + pan))])
            continue
        run = st
        n = 1 if st & 0xF0 in (0xC0, 0xD0) else 2
        due = round(now * 240)
        while due - sent > 0:
            d = min(due - sent, 511)
            out += bytes([0xF1, d - 256]) if d >= 256 else bytes([0xF0, d])
            sent += d
        out += bytes([st]) + tr[i:i + n]
        i += n
    if loop:
        due = round(now * 240)
        while due - sent > 0:
            d = min(due - sent, 511)
            out += bytes([0xF1, d - 256]) if d >= 256 else bytes([0xF0, d])
            sent += d
        return bytes(out) + b"\xff"
    return bytes(out) + b"\x00"


def loops(smf):
    """Whether an iMUSE MIDI file goes back to its start (SysEx $7D $30, a jump)."""
    return b"\x7D\x30\x00\x00\x00" in smf


def compact(track):
    """The same music in fewer bytes: running status, a note's end as the note at
    volume 0 (which is what running status is for: the MT-32 takes no notice of
    how a key is let go), what happens at one moment sorted by channel (each
    channel's own order kept), and no markers."""
    out, p, run, now, wrote = bytearray(), 0, 0x90, 0, 0x90
    moment = []

    def flush():
        nonlocal wrote
        moment.sort(key=lambda m: ((m[0] & 15) != (wrote & 15), m[0] & 15))
        for c, data in moment:
            if c != wrote:
                out.append(c)
                wrote = c
            out.extend(data)
        moment.clear()
    while p < len(track):
        c = track[p]
        p += 1
        if c == 0xF0 and not track[p]:
            c = 0                              # (the end)
        if c in (0xF0, 0xF1):
            now += track[p] + (256 if c == 0xF1 else 0)
            p += 1
            continue
        if 0 < c < 0x80:
            p -= 1
            c = run
        if c & 0xF0 == 0xA0:
            continue
        if now or c in (0, 0xFF):
            flush()
        while now:
            d = min(now, 511)
            out += bytes([0xF1, d - 256]) if d >= 256 else bytes([0xF0, d])
            now -= d
        if c in (0, 0xFF):
            out.append(c)
            break
        run = c
        n = 1 if c & 0xF0 in (0xC0, 0xD0) else 2
        data = track[p:p + n]
        p += n
        if c & 0xF0 == 0x80:
            c, data = 0x90 | c & 15, bytes([data[0], 0])
        moment.append((c, data))
    return bytes(out)


def load_v5_mt32(path):
    """{track number: RO-form track} from a SCUMM v5 resource file (as the
    Amiga CD32 Indy 3's monkey2.001): each SOUN's ROL block, an MT-32
    standard MIDI file, numbered from 1 in file order."""
    with open(path, "rb") as f:
        d = f.read()
    out = {}

    def walk(p, end):
        while p + 8 <= end:
            tag, size = d[p:p + 4], struct.unpack_from(">I", d, p + 4)[0]
            if size < 8 or p + size > end:
                return
            if tag in (b"LECF", b"LFLF", b"SOUN", b"SOU "):
                walk(p + 8, p + size)
            elif tag == b"ROL " and b"MThd" in d[p:p + size]:
                out[len(out) + 1] = midi_to_ro(d[p + 8:p + size])
            p += size
    walk(0, len(d))
    return out


def load_lec_roland(path):
    """{track number: track} from a v4 .LEC (Monkey Island's Roland upgrade,
    DISK09.LEC): its RO sound chunks (size u32, 'RO', C8 00, the track as
    Loom's), numbered from 1 in file order."""
    with open(path, "rb") as f:
        d = bytes(b ^ 0x69 for b in f.read())
    out = {}

    def walk(p, end):
        while p + 6 <= end:
            size, tag = struct.unpack_from("<I2s", d, p)
            if size < 6 or p + size > end:
                return
            if tag == b"RO" and d[p + 6:p + 8] == b"\xc8\x00":
                out[len(out) + 1] = d[p + 8:p + size]
            if tag in (b"LE", b"LF", b"SO"):
                walk(p + 6 + (2 if tag == b"LF" else 0), p + size)
            p += size
    walk(0, len(d))
    return out


def load_tracks(path):
    """Loom with its Roland rooms (a directory), Monkey Island's Roland
    upgrade (a .LEC), or a v5 resource file."""
    if os.path.isdir(path):
        return load_roland(path)
    if path.upper().endswith(".LEC"):
        return load_lec_roland(path)
    return load_v5_mt32(path)


def sysex(*addr_data):
    """A Roland DT1 message to the MT-32: three address bytes, then data."""
    return bytes([0xF0, 0x41, 0x10, 0x16, 0x12, *addr_data, -sum(addr_data) & 127, 0xF7])


RESET = sysex(0x7F, 0x00, 0x00, 0x00)
# after it, for iMUSE's tracks only (ScummVM's IMuseDriver_MT32::initDevice)
IMUSE_INIT = b"".join(
    [sysex(0x10, 0, 0, 0x40, 0, 4, 4, *[4] * 8, 0, *range(1, 10), 0x64),
     sysex(3, 1, 0x10, *bytes.fromhex("406407004a640600416407004b64080045640600"
                                      "44640b0051640500436408005064070042640300"
                                      "4c640700"))] +
    [sysex(5, p * 8 + 4 >> 7, p * 8 + 4 & 127, 0x10, 0, 0) for p in range(128)] +
    [bytes([0xC0 | c, 0, 0xB0 | c, 0x40, 0, 0xB0 | c, 0x7B, 0, 0xB0 | c, 0x0A, 0x3F, 0xE0 | c, 0, 0x40])
     for c in range(16)])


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
        self.map = 0               # a part on channel 1: 0 none, 1 part 8, 2 part 4

    def send(self, out, ev):
        if ev[0] != self.run:
            out.append(ev[0])
            self.run = ev[0]
        out.extend(ev[1:])

    def ch_off(self, out, ch):
        self.send(out, bytes([0xB0 | ch, 0x7B, 0]))

    def assign(self, out, part, channel):
        out.extend(sysex(0x10, 0x00, 0x0D + part - 1, channel - 1))
        self.run = None

    def move_part(self, out, ch):
        """Before an event on channel ch (0-15): the MT-32's factory setup has
        no part on channel 1, so one is moved there when a track uses it
        (mt32_player.asm's header)."""
        if ch == 0 and not self.map:
            self.ch_off(out, 8)
            self.assign(out, 8, 1)
            self.map = 1
        elif ch == 8 and self.map == 1:
            self.ch_off(out, 0)
            self.assign(out, 8, 9)
            self.ch_off(out, 4)
            self.assign(out, 4, 1)
            self.map = 2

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
            if b in (0xF0, 0xF1) and (b == 0xF1 or t[self.pos]):
                self.rem += t[self.pos] + (256 if b == 0xF1 else 0)
                self.pos += 1
            elif b in (0xFF, 0, 0xF0):         # (F0 00, no delay, is the end too)
                self.notes_off(out)
                if b != 0xFF:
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
                self.move_part(out, b & 15)
                self.send(out, bytes([b]) + t[self.pos:self.pos + n])
                self.on.add(b & 15)
                self.pos += n
        return out

    def notes_off(self, out):
        for ch in sorted(self.on):
            self.ch_off(out, ch)


TRACK_BLK = 0x00                     # the tracks' home: blocks $00 on (512K)
PART = 0x4000                        # loaded in 16K parts at $4000
PLAYER = os.path.join(HERE, "..", "..", "build", "coco3", "pcjrdemo", "MTPLAY.BIN")


DISK_ROOM = 150 * 1024          # (a Disk BASIC disk: 68 granules of 2304)
MIN_SECS = 5


def make_disks(gamedir, title, out):
    """The tracks of MIN_SECS or more, on as many disks as they need
    (OUT-1.DSK, OUT-2.DSK, ...)."""
    tracks, seen = [], set()
    for sid, tr in sorted(load_tracks(gamedir).items()):
        if tr in seen:                         # (a repeat of a track)
            continue
        seen.add(tr)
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
    if len(sys.argv) in (4, 5) and sys.argv[1] == "--disk":
        make_disks(sys.argv[2], sys.argv[4] if len(sys.argv) == 5 else "Loom", sys.argv[3])
        return
    if len(sys.argv) != 2:
        raise SystemExit(__doc__.split("\n\n")[-3])
    for sid, tr in sorted(load_tracks(sys.argv[1]).items()):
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
