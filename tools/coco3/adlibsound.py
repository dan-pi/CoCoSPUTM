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
      modulator's AM/VIB/EG/KSR/MULT, KSL/TL, AR/DR, SL/RR (both stored
      inverted) and wave; +8..+12 the carrier's; +13 percussion)
  +151 one MIDI track (running status, ends FF 2F)

The SuperSprite FM+ has a YM2413 (OPLL): nine channels like the OPL2, but
one user instrument at a time beside 15 fixed ones. Each OPL2 patch is
matched to the nearest fixed instrument; the one used most that matches
worst takes the user slot.

  python3 adlibsound.py DIR        (a v3 game or demo: 00.LFL ...)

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


class Patch:
    """One OPL2 instrument from the resource (registers as the chip has them)."""

    def __init__(self, b):
        self.raw = b
        self.fb_con = b[2]
        self.op = []
        for k in (3, 8):                     # modulator, carrier
            self.op.append(dict(
                chr=b[k], ksl_tl=b[k + 1],
                ar_dr=(~b[k + 2]) & 0xFF, sl_rr=(~b[k + 3]) & 0xFF,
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


def note_counts(track):
    """Note-ons per MIDI channel in the track (for picking the user slot)."""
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
    while i < len(track):
        vlq()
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
        elif st in (0xF0, 0xF7):
            i += vlq()
        elif hi in (0xC0, 0xD0):
            i += 1
        else:
            if hi == 0x90 and track[i + 1]:
                count[st & 15] = count.get(st & 15, 0) + 1
            i += 2
    return count


def map_instruments(inst, track):
    """[(channel, rom index 1-15 or 0 for the user slot, distance, Patch)],
    and the user instrument's 8 bytes (or None)."""
    use = note_counts(track)
    best = []
    for ch, p in inst:
        o = p.to_opll()
        k, dist = min(((k, distance(o, r)) for k, (_, r) in enumerate(OPLL_ROM)),
                      key=lambda t: t[1])
        best.append([ch, k + 1, dist, p])
    user = max(best, key=lambda t: t[2] * use.get(t[0], 0), default=None)
    if user and use.get(user[0], 0):
        user[1] = 0
        return [tuple(b) for b in best], user[3].to_opll()
    return [tuple(b) for b in best], None


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__.split("\n\n")[-2])
    for sid, a in sorted(load_adlib_v3(sys.argv[1]).items()):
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
