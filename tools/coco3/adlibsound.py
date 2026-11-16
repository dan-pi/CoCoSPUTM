#!/usr/bin/env python3
"""SPUTM-CoCo - SCUMM v3 AdLib music: extract, and map to the YM2413

Loom and Indiana Jones and the Last Crusade (DOS, EGA) keep each sound as a
PCjr block (size u16 ...) followed by an AdLib block. The AdLib block, as
ScummVM reads it (sound.cpp, readSoundResourceSmallHeader and
convertADResource), from its start:

  +0  size u16, 4 bytes
  +6  0x80 for music (else a sound effect)
  +7  ticks (the speed)   +8 play once (0: loops)
  +14 instrument count (8)   +15 8 MIDI channels (1-16)
  +23 8 instruments x 16 bytes (OPL2: +2 feedback/connection, +3..+7 the
      modulator's AM/VIB/EG/KSR/MULT, KSL/TL, AR/DR, SL/RR and wave, as the
      OPL2's registers take them; +8..+12 the carrier's; +13 percussion)
  +151 one MIDI track (running status, ends FF 2F)

The SuperSprite FM+ has a YM2413 (OPLL): nine channels like the OPL2, but
one user instrument at a time beside 15 fixed ones. Each OPL2 patch is
matched to the nearest fixed instrument; the one used most that matches
worst takes the user slot.

  python3 adlibsound.py DIR        (a v3 game or demo: 00.LFL ...)
  python3 adlibsound.py --tables src/platform/coco3/opll_notes.asm
  python3 adlibsound.py --disk DIR[,DIR...] TITLE OUT.DSK   (make adlibdemo first)

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import os
import struct
import sys

# The YM2413's fixed instruments (emu2413's dump), 8 register bytes each:
# 0/1 AM VIB EG KSR MULT (mod/car), 2 KSL TL (mod), 3 KSL(car) DC DM FB,
# 4/5 AR DR, 6/7 SL RR.
OPLL_ROM = [
    ("violin",      "71611e17d0780017"),
    ("guitar",      "13411a0dd8f72313"),
    ("piano",       "13019900f2c42123"),
    ("flute",       "11610e078d647027"),
    ("clarinet",    "32211e06e1760128"),
    ("oboe",        "31221605e0710018"),
    ("trumpet",     "21611d0782811107"),
    ("organ",       "33212d13b0700007"),
    ("horn",        "61611b0664651017"),
    ("synthesizer", "41610b1885f08107"),
    ("harpsichord", "33018311eaef1004"),
    ("vibraphone",  "17c12407f8f82212"),
    ("synth bass",  "61500c05d2f54042"),
    ("acoustic bass", "01015503e9900302"),
    ("electric guitar", "41418903f1e4c013"),
]
OPLL_ROM = [(n, bytes.fromhex(h)) for n, h in OPLL_ROM]


def _rd(path):
    with open(path, "rb") as f:
        return bytes(b ^ 0xFF for b in f.read())


def load_adlib_v3(gamedir):
    """{sound id: AdLib block} for the v3 game in gamedir."""
    d = _rd(os.path.join(gamedir, "00.LFL"))
    n = struct.unpack_from("<H", d, 2)[0]
    p = 4 + 4 * n
    tabs = []
    for _ in range(4):
        c = d[p]
        p += 1
        rooms = d[p:p + c]
        p += c
        tabs.append((rooms, struct.unpack_from(f"<{c}H", d, p)))
        p += 2 * c
    files, out = {}, {}
    for sid, (room, off) in enumerate(zip(*tabs[3])):
        path = os.path.join(gamedir, f"{room:02d}.LFL")
        if room in (0, 255) or not os.path.exists(path):
            continue
        f = files.setdefault(room, _rd(path))
        if off + 2 > len(f):
            continue
        q = off + struct.unpack_from("<H", f, off)[0]     # past the PCjr block
        if q + 8 > len(f):
            continue
        size = struct.unpack_from("<H", f, q)[0]
        if 8 <= size <= len(f) - q:
            out[sid] = f[q:q + size]
    return out


def load_adlib_v4(lec):
    """{sound number: AdLib block} for a v4 game (.LEC: Monkey Island, the
    Passport to Adventure sampler): each SO block's AD chunk (size u32 +
    'AD'), numbered as pcjrsound.load_sounds_v4 numbers the sounds. The
    chunk is the v3 block with 2 more header bytes, so it is returned from
    its third byte on (the v3 offsets then hold)."""
    with open(lec, "rb") as f:
        d = bytes(b ^ 0x69 for b in f.read())
    out, n = {}, [0]

    def walk(p, end):
        while p + 6 <= end:
            size, tag = struct.unpack_from("<I2s", d, p)
            if size < 6 or p + size > end:
                return
            if tag == b"SO":
                n[0] += 1
            if tag == b"AD" and n[0]:
                out.setdefault(n[0], d[p + 2:p + size])
            if tag in (b"LE", b"LF", b"SO"):
                walk(p + 6 + (2 if tag == b"LF" else 0), p + size)
            p += size
    walk(0, len(d))
    return out


def load_adlib(path):
    """A v3 game directory or a v4 .LEC file."""
    return load_adlib_v4(path) if path.upper().endswith(".LEC") else load_adlib_v3(path)


class Patch:
    """One OPL2 instrument from the resource (registers as the chip has them)."""

    def __init__(self, b):
        self.raw = b
        self.fb_con = b[2]
        self.op = []
        for k in (3, 8):                     # modulator, carrier
            self.op.append(dict(
                chr=b[k], ksl_tl=b[k + 1],
                ar_dr=b[k + 2], sl_rr=b[k + 3],
                wave=b[k + 4] & 3))
        self.perc = b[13]

    def to_opll(self):
        """The nearest YM2413 user instrument (8 register bytes): one
        multiplier/EG/AM/VIB set per operator, the modulator's KSL and level,
        feedback, and half-sine for OPL2 waves 1-3."""
        m, c = self.op
        r = bytearray(8)
        r[0] = m["chr"]
        r[1] = c["chr"]
        r[2] = (m["ksl_tl"] & 0xC0) | (m["ksl_tl"] & 0x3F)
        r[3] = ((c["ksl_tl"] & 0xC0) | (0x10 if c["wave"] else 0) |
                (0x08 if m["wave"] else 0) | ((self.fb_con >> 1) & 7))
        r[4], r[5] = m["ar_dr"], c["ar_dr"]
        r[6], r[7] = m["sl_rr"], c["sl_rr"]
        return bytes(r)


def distance(a, b):
    """How far two YM2413 instruments are apart, by their envelope shape,
    multipliers, modulation depth and feedback (weighted by ear)."""
    d = 0
    for k in (0, 1):                                   # multiplier, EG type
        d += 3 * abs((a[k] & 15) - (b[k] & 15)) + 4 * (((a[k] ^ b[k]) >> 5) & 1)
    d += abs((a[2] & 63) - (b[2] & 63)) // 2           # modulation depth
    d += 2 * abs((a[3] & 7) - (b[3] & 7))              # feedback
    for k in (4, 5, 6, 7):                             # AR DR / SL RR
        d += 2 * abs((a[k] >> 4) - (b[k] >> 4)) + abs((a[k] & 15) - (b[k] & 15))
    return d


def parse_music(a):
    """(ticks, loops, [(channel, Patch)], track) for a music block, else None."""
    if len(a) < 152 or a[6] != 0x80:
        return None
    ticks, once, n = a[7], a[8], a[14]
    inst = []
    for i in range(min(n, 8)):
        inst.append((a[15 + i] - 1, Patch(a[23 + 16 * i:23 + 16 * i + 16])))
    return ticks, not once, inst, a[151:]


def note_counts(track, native=True):
    """Note-ons per MIDI channel in the track (for picking the user slot), at
    most 127 each. The track is an event, then (delay, event) pairs, as the
    player reads it; native tracks (Loom, Indy 3) take every 9x as a note on."""
    count, i, run = {}, 0, 0
    def vlq():
        nonlocal i
        v = 0
        while i < len(track):
            b = track[i]
            i += 1
            v = (v << 7) | (b & 0x7F)
            if not b & 0x80:
                break
        return v
    for _ in range(0xFFFF):
        if i >= len(track):
            break
        st = track[i]
        if st & 0x80:
            i += 1
            if st < 0xF0:
                run = st
        else:
            st = run
        hi = st & 0xF0
        if st == 0xFF:
            t = track[i]
            i += 1
            ln = vlq()
            i += ln
            if t == 0x2F:
                break
        elif st >= 0xF0:
            ln = vlq()
            i += ln
        elif hi in (0xC0, 0xD0):
            i += 1
        else:
            if hi == 0x90 and (native or track[i + 1]):
                count[st & 15] = min(127, count.get(st & 15, 0) + 1)
            i += 2
        vlq()
    return count


def map_instruments(inst, track, native=True):
    """[(channel, rom index 1-15 or 0 for the user slot, distance, Patch)],
    and the user instrument's 8 bytes (or None). The user slot goes to the
    instrument with the biggest distance x notes (the first of equals), if
    that is not 0; distances count at most 255 (the 6809 does the same)."""
    use = note_counts(track, native)
    best = []
    for ch, p in inst:
        o = p.to_opll()
        k, dist = min(((k, distance(o, r)) for k, (_, r) in enumerate(OPLL_ROM)),
                      key=lambda t: t[1])
        best.append([ch, k + 1, min(dist, 255), p])
    user, key = None, 0
    for b in best:
        k = b[2] * use.get(b[0], 0)
        if k > key:
            user, key = b, k
    if user:
        user[1] = 0
        return [tuple(b) for b in best], user[3].to_opll()
    return [tuple(b) for b in best], None


# ---- the CoCo's form, and its reference player ---------------------------
#
# Loom and Indy 3 play their AdLib tracks through their own player (ScummVM's
# Player_AD: "native"); the v4 games' go through iMuse as MIDI (ScummVM's
# convertADResource). The 6809 player (opll_player.asm) does either, from a
# 48-byte header in front of the game's track, big-endian:
#   +0  steps per 1/60 s frame x 256 (u16)
#   +2  flags: 1 loops, 2 native, 4 drums (YM2413 rhythm mode: channels 0-5
#       melodic)                        +3  delays >> this (native)
#   +4  steps before the first event    +5  the loop's start in the track (u16)
#   +7  steps before the loop's first event
#   +8  the YM2413 user instrument (registers 0-7)
#   +16 per MIDI channel 0-15: its YM2413 instrument << 4 | volume (native:
#       the instrument's own level; MIDI: 0, the note's velocity)
#   +32 per MIDI channel 0-15: its drum's bit in register $0E (bass drum,
#       snare, tom, cymbal, hi-hat: the instrument's rhythm number, as
#       Player_AD's), set on a note on, cleared on a note off; 0: no drum
#   +48 the track: an event, then (delay, event) pairs, to FF 2F. Its tempo
#       events (FF 51 03) carry the new step instead (u16, then 0).
# Native timing (Player_AD): 472 calls a second, each adding the speed to a
# count that steps the track at 473 (Loom; the speed doubled) or 256; delays
# >> 2 (Loom) or 1, at least 1; Loom's tempo events set the speed to
# 0x73000 / their first two bytes; 40 steps before the first event; loops to
# the header's loop start. MIDI timing: ppqn 480, the tempo from the
# resource's ticks (as convertADResource), 160 steps (ppqn / 3) before the
# first event and the loop's.

OPLL_HZ = 3579545 / 72
HEADER = 48
PIANO = 3
DRUM_BITS = (0x00, 0x10, 0x08, 0x04, 0x02, 0x01)   # Player_AD's _mdvdrTable
# the drums' fixed pitches and volumes (rhythm mode's channels 6-8)
RHYTHM_SETUP = ((0x16, 0x20), (0x17, 0x50), (0x18, 0xC0), (0x26, 0x05), (0x27, 0x05),
                (0x28, 0x01), (0x36, 0x02), (0x37, 0x22), (0x38, 0x22), (0x0E, 0x20))


def fnum_block(freq):
    """(F-number, block) for a frequency in Hz."""
    for block in range(8):
        f = int(round(freq * (1 << (19 - block)) / OPLL_HZ))
        if f < 512:
            return max(1, f), block
    return 511, 7


def note_table():
    """128 u16s, block << 9 | F-number, one per MIDI note."""
    out = []
    for n in range(128):
        f, b = fnum_block(440.0 * 2 ** ((n - 69) / 12))
        out.append((b << 9) | f)
    return out


NOTES = note_table()
NATIVE_TRANSPOSE = 12     # Player_AD's note 31 is 24.3 Hz: MIDI's note 19


def _native_step(speed, loom):
    """Steps per 1/60 s frame x 256 for Player_AD's speed (472 calls a
    second, 473 or 256 to a step): 4.2578 or 7.8672 x speed as the 6809 does it,
    by shifts (within 0.01%), at most $FFFF."""
    if loom:
        return min(0xFFFF, 4 * speed + (speed >> 2) + (speed >> 7))
    return 0xFFFF if speed >= 8192 else 8 * speed - (speed >> 3) - (speed >> 7)


def _midi_step(us_per_quarter):
    return min(0xFFFF, round(256 * (1e6 / 60) / (us_per_quarter / 480)))


def _patch_tempos(track, step_of):
    """The track with each FF 51 03 event's data replaced by its step."""
    t, i = bytearray(track), 0
    while i + 5 < len(t):
        if t[i] == 0xFF and t[i + 1] == 0x51 and t[i + 2] == 3:
            st = step_of(t[i + 3] << 16 | t[i + 4] << 8 | t[i + 5])
            t[i + 3:i + 6] = bytes([st >> 8, st & 0xFF, 0])
            i += 6
        else:
            i += 1
    return bytes(t)


def convert(a, game="loom"):
    """A music block in the CoCo's form, or None. game: "loom", "indy3"
    (native players) or "v4" (MIDI)."""
    m = parse_music(a)
    if not m:
        return None
    ticks, loops, inst, track = m
    native = game in ("loom", "indy3")
    rows, user = map_instruments(inst, track, native)
    loom = game == "loom"
    chan = [PIANO << 4] * 16
    drum = [0] * 16
    for ch, k, _dist, p in rows:
        if 0 <= ch < 16:
            vol = min(15, (p.op[1]["ksl_tl"] & 63) >> 2) if native else 0
            chan[ch] = (k << 4) | vol
            if 1 <= p.perc <= 5:
                drum[ch] = DRUM_BITS[p.perc]
    drums = 4 if any(drum) else 0
    if native:
        step = _native_step(ticks * (2 if loom else 1), loom)
        track = _patch_tempos(track, lambda v: 0xFFFF if max(1, v >> 8) < 31 else _native_step(0x73000 // (v >> 8), loom))
        loop_at = struct.unpack_from("<H", a, 9)[0] if loops else 0
        hdr = struct.pack(">HBBBHB", step, (1 if loops else 0) | 2 | drums, 2 if loom else 1, 40,
                          loop_at, 0)
    else:
        step = _midi_step(500000 * 256 / ticks)
        track = _patch_tempos(track, _midi_step)
        hdr = struct.pack(">HBBBHB", step, (1 if loops else 0) | drums, 0, 160, 0, 160)
    return hdr + (user or bytes(8)) + bytes(chan) + bytes(drum) + track


class Player:
    """What the 6809 player does, frame by frame: register writes out."""

    def __init__(self, res):
        self.r = res
        self.step = struct.unpack_from(">H", res, 0)[0]
        self.loops = res[2] & 1
        self.native = res[2] & 2
        self.drums = res[2] & 4
        self.nv = 6 if self.drums else 9      # (rhythm mode takes channels 6-8)
        self.rhy = 0
        self.shift = res[3]
        self.loop_at = HEADER + struct.unpack_from(">H", res, 5)[0]
        self.loop_lead = res[7]
        self.chan = res[16:32]
        self.drum = res[32:48]
        self.voice = [None] * 9          # (midi channel, note) or None
        self.steal = 0
        self.run = 0
        self.out = []
        for k in range(8):
            self.w(k, res[8 + k])
        for v in range(9):
            self.w(0x20 + v, 0)
            self.w(0x30 + v, 0x0F)
        if self.drums:
            for r, v in RHYTHM_SETUP:
                self.w(r, v)
        self.pos = HEADER
        self.rem = res[4] << 8                # the track starts with an event
        self.done = False

    def w(self, reg, val):
        self.out.append((reg, val & 0xFF))

    def vlq(self):
        v = 0
        while True:
            b = self.r[self.pos]
            self.pos += 1
            v = ((v << 7) | (b & 0x7F)) & 0xFFFF
            if not b & 0x80:
                return v

    def delay(self):
        v = self.vlq()
        d = v >> self.shift
        return 1 if v and not d else d

    def pitch(self, n):
        return NOTES[max(0, n - NATIVE_TRANSPOSE) if self.native else n]

    def note_on(self, ch, n, vel):
        c = self.chan[ch]
        if self.drum[ch]:
            self.rhy |= self.drum[ch]
            self.w(0x0E, 0x20 | self.rhy)
            return
        hit = None
        for v in range(self.nv):
            if self.voice[v] == (ch, n):
                hit = v
                break
        if hit is None:
            for v in range(self.nv):
                if self.voice[v] is None:
                    hit = v
                    break
        if hit is None:
            hit = self.steal
            self.steal = (self.steal + 1) % self.nv
        if self.voice[hit] is not None:
            self.w(0x20 + hit, 0)                         # restrike
        fb = self.pitch(n)
        self.w(0x30 + hit, c if self.native else c | (15 - (vel >> 3)))
        self.w(0x10 + hit, fb)
        self.w(0x20 + hit, 0x10 | (fb >> 8))
        self.voice[hit] = (ch, n)

    def note_off(self, ch, n):
        for v in range(self.nv):
            if self.voice[v] == (ch, n):
                self.w(0x20 + v, self.pitch(n) >> 8)     # key off; it releases
                self.voice[v] = None
                return
        if self.drum[ch]:                                 # a drum's bit off
            self.rhy &= ~self.drum[ch] & 0xFF
            self.w(0x0E, 0x20 | self.rhy)

    def event(self):
        """One event at pos; False at the track's end."""
        r = self.r
        st = r[self.pos]
        if st & 0x80:
            self.pos += 1
            if st < 0xF0:
                self.run = st
        else:
            st = self.run
        hi = st & 0xF0
        if st == 0xFF:
            t = r[self.pos]
            self.pos += 1
            ln = self.vlq()
            if t == 0x51:
                self.step = r[self.pos] << 8 | r[self.pos + 1]
            self.pos += ln
            return t != 0x2F
        if st in (0xF0, 0xF7):
            ln = self.vlq()
            self.pos += ln
        elif hi == 0x90 and (self.native or r[self.pos + 1]):
            self.note_on(st & 15, r[self.pos], r[self.pos + 1])
            self.pos += 2
        elif hi in (0x80, 0x90):
            self.note_off(st & 15, r[self.pos])
            self.pos += 2
        elif hi in (0xC0, 0xD0):
            self.pos += 1
        else:
            self.pos += 2
        return True

    def frame(self):
        """One frame's writes; [] once the track has ended (and not looped)."""
        self.out = []
        if self.done:
            return self.out
        self.rem -= self.step
        while self.rem <= 0:
            if not self.event():
                for v in range(self.nv):
                    if self.voice[v] is not None:
                        self.note_off(*self.voice[v])
                if not self.loops:
                    if self.drums:
                        self.rhy = 0
                        self.w(0x0E, 0x20)                # the drums off
                    self.done = True
                    return self.out
                self.pos = self.loop_at
                self.rem += self.loop_lead << 8
                if self.native:
                    continue                  # (the loop starts with an event)
                continue
            self.rem += self.delay() << 8
        return self.out


def write_tables(path):
    """opll_notes.asm: the note table the 6809 player looks up."""
    with open(path, "w") as f:
        f.write("; SPUTM-CoCo - MIDI note -> YM2413 block << 1 | F-number bit 8, F-number\n"
                "; (made by tools/coco3/adlibsound.py --tables; YM2413 at 3.579545 MHz)\n\n"
                "        SECTION code\n\nadlib_notes     EXPORT\nadlib_notes\n")
        for k in range(0, 128, 8):
            f.write("        FDB     " + ",".join(f"${v:04X}" for v in NOTES[k:k + 8]) + "\n")
        f.write("\n        ENDSECTION\n")


def opl_note_table():
    """128 u16s for an OPL2/3 (49716 Hz): block << 10 | F-number (10 bits), so
    the high byte is register $B0's (block, F-number bits 8-9), the low $A0's."""
    out = []
    for n in range(128):
        freq = 440.0 * 2 ** ((n - 69) / 12)
        for b in range(8):
            f = int(round(freq * (1 << (20 - b)) / 49716.0))
            if f < 1024:
                break
        out.append((b << 10) | min(f, 1023))
    return out


def write_tables_opl(path):
    """opl_notes.asm: the same table, for the OPL driver."""
    with open(path, "w") as f:
        f.write("; SPUTM-CoCo - MIDI note -> OPL2/3 block << 2 | F-number bits 8-9, F-number\n"
                "; low byte (made by tools/coco3/adlibsound.py --tables-opl; 49716 Hz)\n\n"
                "        SECTION code\n\nadlib_notes     EXPORT\nadlib_notes\n")
        t = opl_note_table()
        for k in range(0, 128, 8):
            f.write("        FDB     " + ",".join(f"${v:04X}" for v in t[k:k + 8]) + "\n")
        f.write("\n        ENDSECTION\n")


TRACK_AT = 0x2800
TRACK_MAX = 0x8000 - TRACK_AT           # (CLEAR 200,&H1FFF: BASIC below)
PLAYER = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..",
                      "build", "coco3", "pcjrdemo", "ADPLAY.BIN")


def make_disk(gamedir, title, out):
    """A Disk BASIC disk that plays the game's AdLib tracks (RUN"PLAY") on a
    SuperSprite FM+. For the player's own use: it holds the game's data."""
    import subprocess
    import tempfile
    tracks, seen = [], set()
    paths = gamedir.split(",")                # (several game disks: a,b,...)
    found = []
    for d, path in enumerate(paths, 1):
        for sid, a in sorted(load_adlib(path).items()):
            tempo = ("v4" if path.upper().endswith(".LEC") else
                     "indy3" if os.path.exists(os.path.join(path, "INDY3.EXE")) else "loom")
            found.append((f"D{d} {sid}" if len(paths) > 1 else str(sid), a, tempo))
    for sid, a, loom in found:
        res = convert(a, loom)
        if not res or len(res) > TRACK_MAX or res in seen:
            continue
        p, n = Player(res), 0
        while not p.done and n < 60 * 600:
            p.frame()
            n += 1
        if n >= 60:
            seen.add(res)
            tracks.append((sid, n / 60, res))
    if not tracks:
        raise SystemExit("no AdLib tracks found")
    with tempfile.TemporaryDirectory() as tmp:
        files = [f"ADPLAY.BIN={PLAYER}"]
        lines = ["10 PCLEAR 1:CLEAR 200,&H1FFF:LOADM\"ADPLAY\"",
                 f"20 CLS:PRINT \"{title.upper()[:32]}\":PRINT \"ADLIB MUSIC (SUPERSPRITE FM+)\":PRINT"]
        n = 30
        for k, (sid, secs, res) in enumerate(tracks, 1):
            path = os.path.join(tmp, f"T{k}.BIN")
            with open(path, "wb") as f:
                f.write(bytes([0, len(res) >> 8, len(res) & 0xFF, TRACK_AT >> 8, TRACK_AT & 0xFF]) +
                        res + bytes([0xFF, 0, 0, TRACK_AT >> 8, TRACK_AT & 0xFF]))
            files.append(f"T{k}.BIN={path}")
            length = "LOOPS" if res[2] else f"{secs:.0f}S"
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
        subprocess.run([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                                     "mkdsk.py"), "dsk", out] + files, check=True)
    for k, (sid, secs, res) in enumerate(tracks, 1):
        print(f"  T{k}: sound {sid}, {secs:.0f} s, {len(res)} bytes")


def main():
    if len(sys.argv) == 5 and sys.argv[1] == "--disk":
        make_disk(*sys.argv[2:])
        return
    if len(sys.argv) == 3 and sys.argv[1] == "--tables-opl":
        write_tables_opl(sys.argv[2])
        sys.exit(0)
    if len(sys.argv) == 3 and sys.argv[1] == "--tables":
        write_tables(sys.argv[2])
        return
    if len(sys.argv) != 2:
        raise SystemExit(__doc__.split("\n\n")[-2])
    for sid, a in sorted(load_adlib(sys.argv[1]).items()):
        m = parse_music(a)
        if not m:
            continue
        ticks, loops, inst, track = m
        rows, user = map_instruments(inst, track)
        use = note_counts(track)
        print(f"sound {sid}: {len(a)} bytes, ticks {ticks}, "
              f"{'loops' if loops else 'once'}, track {len(track)} bytes")
        for ch, k, dist, p in rows:
            name = "user" if k == 0 else OPLL_ROM[k - 1][0]
            perc = " percussion" if p.perc else ""
            print(f"   ch {ch + 1:2d}: {use.get(ch, 0):4d} notes -> {name} ({dist}){perc}")
        if user:
            print(f"   user instrument {user.hex()}")


if __name__ == "__main__":
    main()
