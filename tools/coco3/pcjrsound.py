#!/usr/bin/env python3
# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""CoCoSPUTM - the PC version's PCjr/Tandy 3-voice sound, extracted

The enhanced (v2) DOS Maniac Mansion plays its music and effects on the
PCjr / Tandy 1000 sound chip (SN76489: three square-wave tones and a noise
voice) from note scripts in its sound resources. This reads the player's
own DOS files (00.LFL-53.LFL), plays every sound through a Python port of
the game's player (ScummVM's Player_V2, PCjr mode: four channels stepped
236 times a second) and records what the chip is told, 60 times a second:

  * SN76489 state per tick: for each tone voice its 10-bit divider and
    4-bit attenuation (15 = off), for the noise voice its mode and rate;
    the CoCo's Games Master Cartridge has the same chip;
  * the same as AY-3-8913 writes for the Tandy Speech/Sound Cartridge, in
    aymusic.py's stream format (tone periods carry over unchanged: the AY
    there runs at half the SN76489's clock and divides by 16, not 32;
    loudness 2 dB a step on one, about 3 dB on the other; the noise voice
    shares an AY channel);
  * optionally a WAV of each sound (an SN76489 rendered at 22,050 Hz), to
    hear what was extracted.

  python3 pcjrsound.py DOSDIR OUTDIR [--wav] [--ids 50,44]

OUTDIR gets sounds.json (per sound: priority, length in ticks, whether it
loops, the SN76489 ticks) and NN.ay (the AY stream). Nothing from the game
goes into the repository: it's made from the player's files.
"""

import argparse
import json
import math
import os
import struct
import sys
import wave

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gameconv  # noqa: E402
from pcjr_tables import (FREQMOD_LENGTHS, FREQMOD_OFFSETS, FREQMOD_TABLE, HULL_OFFSETS,  # noqa: E402
                         HULLS, NOTE_LENGTHS, PCJR_FREQ_TABLE)

PLAYER_HZ = 236                 # the player's tick (the PC timer it ran from)
TICK_HZ = 60                    # the CoCo's
HEADER = 4                      # size u16 + 2: then priority, restartable
SN_CLOCK = 3579545              # the PCjr's SN76489
MAX_TICKS = 60 * 60 * 4         # (4 minutes: a looping sound is cut there)

FIELDS = ("time_left", "next_cmd", "base_freq", "freq_delta", "freq", "volume",
          "volume_delta", "tempo", "inter_note_pause", "transpose", "note_length",
          "hull_curve", "hull_offset", "hull_counter", "freqmod_table", "freqmod_offset",
          "freqmod_incr", "freqmod_multiplier", "freqmod_modulo", "u0", "u1", "u2", "u3",
          "music_timer", "music_script_nr")


def s16(v):
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


class Channel:
    def __init__(self):
        self.a = [0] * len(FIELDS)     # the 16-bit words, as the original's array

    def __getattr__(self, name):
        return self.a[FIELDS.index(name)]

    def set(self, name, v):
        self.a[FIELDS.index(name)] = v & 0xFFFF


class PlayerV2:
    """ScummVM's Player_V2Base, PCjr, one sound at a time (the queue too)."""

    def __init__(self, sounds):
        self.sounds = sounds
        self.ch = [Channel() for _ in range(5)]   # (a 5th for out-of-range clears)
        self.current_nr = self.next_nr = 0
        self.data = self.next_data = None
        self.retaddr = 0

    # -- queue --
    def chain(self, nr, data):
        self.current_nr, self.data = nr, data
        for i in range(4):
            self.ch[i] = Channel()
            self.ch[i].set("music_script_nr", nr)
            if data:
                nc = struct.unpack_from("<H", data, HEADER + 10 + 2 * i)[0]
                self.ch[i].set("next_cmd", nc)
                if nc:
                    self.ch[i].set("time_left", 1)

    def chain_next(self):
        if self.next_nr:
            self.chain(self.next_nr, self.next_data)
            self.next_nr, self.next_data = 0, None

    def start(self, nr):
        data = self.sounds[nr]
        cprio = self.data[HEADER] if self.data else 0
        prio = data[HEADER]
        nprio = self.next_data[HEADER] if self.next_data else 0
        restartable = data[HEADER + 1]
        if not self.current_nr or cprio <= prio:
            tnr, tprio, tdata = self.current_nr, cprio, self.data
            self.chain(nr, data)
            nr, prio, data = tnr, tprio, tdata
            restartable = data[HEADER + 1] if data else 0
        if not self.current_nr:
            nr = 0
            self.next_nr, self.next_data = 0, None
        if nr != self.current_nr and restartable and (not self.next_nr or nprio <= prio):
            self.next_nr, self.next_data = nr, data

    def playing(self, nr):
        return self.current_nr == nr or self.next_nr == nr

    # -- the script --
    def execute(self, idx):
        d = self.data
        cur = self.ch[idx]
        chan = cur
        if cur.next_cmd == 0:
            return self.check_stopped()
        p = cur.next_cmd
        while True:
            op = d[p]
            p += 1
            if op >= 0xF8:
                if op == 0xF8:
                    chan.set("hull_curve", HULL_OFFSETS[d[p] // 2])
                    p += 1
                elif op == 0xF9:
                    chan.set("freqmod_table", FREQMOD_OFFSETS[d[p] // 4])
                    chan.set("freqmod_modulo", FREQMOD_LENGTHS[d[p] // 4])
                    p += 1
                elif op in (0xFA, 0xFD):
                    if op == 0xFD:
                        v = struct.unpack_from("<H", d, p)[0] // 50   # (sizeof ChannelInfo)
                        p += 2
                        chan = self.ch[v if v < 5 else 4]
                    for f in ("next_cmd", "base_freq", "freq_delta", "freq", "volume",
                              "volume_delta", "inter_note_pause", "transpose", "hull_curve",
                              "hull_offset", "hull_counter", "freqmod_table", "freqmod_offset",
                              "freqmod_incr", "freqmod_multiplier", "freqmod_modulo"):
                        chan.set(f, 0)
                elif op == 0xFB:
                    p = self.retaddr
                elif op == 0xFC:
                    off = struct.unpack_from("<H", d, p)[0]
                    p += 2
                    self.retaddr = p
                    p = off
                elif op == 0xFE:
                    k = d[p]
                    off = s16(struct.unpack_from("<H", d, p + 1)[0])
                    p += 3
                    v = chan.a[k // 2]
                    if v:
                        chan.a[k // 2] = (v - 1) & 0xFFFF
                    if not v or chan.a[k // 2]:
                        p += off
                elif op == 0xFF:
                    k = d[p]
                    v = struct.unpack_from("<H", d, p + 1)[0]
                    p += 3
                    chan.a[k // 2] = v
                    if k == 0:
                        break
                # (0xF8-0xFF others: nothing)
            else:
                ended = False
                while True:
                    dest = self.ch[(op >> 5) & 3]
                    if not op & 0x80:
                        tempo = chan.tempo or 1
                        chan.set("time_left", tempo * NOTE_LENGTHS[op & 0x1F])
                        note = d[p]
                        p += 1
                        last = note & 0x80
                        note &= 0x7F
                        if note == 0x7F:
                            ended = True
                            break
                    else:
                        chan.set("time_left", ((op & 7) << 8) | d[p])
                        p += 1
                        if op & 0x10:
                            ended = True
                            break
                        last = 0
                        note = d[p] & 0x7F
                        p += 1
                    dest.set("time_left", chan.time_left)
                    dest.set("note_length", chan.time_left - dest.inter_note_pause)
                    note = s16(note + dest.transpose)
                    while note < 0:
                        note += 12
                    octave, note = note // 12, note % 12
                    dest.set("hull_offset", 0)
                    dest.set("hull_counter", 1)
                    if dest is self.ch[3]:
                        dest.set("hull_curve", 196 + note * 12)
                        f = 384 - 64 * octave
                    else:
                        f = PCJR_FREQ_TABLE[note] >> octave
                    dest.set("freq", f)
                    dest.set("base_freq", f)
                    if last:
                        ended = True
                        break
                    op = d[p]
                    p += 1
                if ended:
                    break
        chan = cur
        if chan.time_left:
            chan.set("next_cmd", p)
            return
        chan.set("next_cmd", 0)
        self.check_stopped()

    def check_stopped(self):
        if any(self.ch[i].time_left for i in range(4)):
            return
        self.current_nr, self.data = 0, None
        self.chain_next()

    def next_freqs(self, i):
        c = self.ch[i]
        c.set("volume", c.volume + c.volume_delta)
        c.set("base_freq", c.base_freq + c.freq_delta)
        if c.freqmod_modulo > 0:
            c.set("freqmod_offset", (c.freqmod_offset + c.freqmod_incr) % c.freqmod_modulo)
        else:
            c.set("freqmod_offset", 0)
        m = FREQMOD_TABLE[c.freqmod_table + (c.freqmod_offset >> 4)] * c.freqmod_multiplier
        m = int(m / 256)                               # (C: towards zero)
        c.set("freq", m + c.base_freq)
        if c.note_length:
            c.set("note_length", c.note_length - 1)
            if not c.note_length:
                c.set("hull_offset", 16)
                c.set("hull_counter", 1)
        c.set("time_left", c.time_left - 1)
        if not c.time_left:
            self.execute(i)
        if c.hull_counter:
            c.set("hull_counter", c.hull_counter - 1)
            if not c.hull_counter:
                while True:
                    k = c.hull_curve + c.hull_offset // 2
                    if HULLS[k + 1] == -1:
                        c.set("volume", HULLS[k])
                        if HULLS[k] == 0:
                            c.set("volume_delta", 0)
                        c.set("hull_offset", c.hull_offset + 4)
                    else:
                        c.set("volume_delta", HULLS[k])
                        c.set("hull_counter", HULLS[k + 1])
                        c.set("hull_offset", c.hull_offset + 4)
                        break

    def tick(self):
        for i in range(4):
            if self.ch[i].time_left:
                self.next_freqs(i)

    # -- what the chip is told (generatePCjrSamples) --
    def chip(self):
        """[(divider, attenuation)] x3, then (noise mode, rate, attenuation);
        attenuation 15 = off. Noise: mode 1 white / 0 periodic, rate 0-2
        (clock/512, /1024, /2048) or 3 (voice 3's divider)."""
        out = []
        for i in range(4):
            c = self.ch[i]
            f = c.freq >> 6
            att = (65535 - c.volume) >> 12 if (c.volume and c.time_left) else 15
            if i < 3:
                out.append((min(f, 1023), att))
            else:
                out.append((1 if f & 4 else 0, f & 3, att))
        return out


# ---- the game's sounds ------------------------------------------------------

def load_sounds(dosdir):
    def rd(n):
        with open(os.path.join(dosdir, f"{n:02d}.LFL"), "rb") as f:
            return bytes(b ^ 0xFF for b in f.read())
    idx = gameconv.parse_index(rd(0))
    t = idx["tables"]["sound"]
    files, sounds = {}, {}
    for sid, (room, off) in enumerate(zip(t["room"], t["offset"])):
        if room in (0, 255) or not os.path.exists(os.path.join(dosdir, f"{room:02d}.LFL")):
            continue
        if room not in files:
            files[room] = rd(room)
        f = files[room]
        if off + HEADER + 18 > len(f):
            continue
        size = struct.unpack_from("<H", f, off)[0]
        if size < HEADER + 18 or off + size > len(f):
            continue                       # (stray entries: not a resource)
        sounds[sid] = f[off:off + size]
    load_sounds.rooms = {sid: t["room"][sid] for sid in sounds}
    return sounds


def load_sounds_v3(dosdir):
    """SCUMM v3 (Indiana Jones and the Last Crusade, Loom; EGA): 00.LFL's
    objects are 4 bytes each, the tables as v2's; resources as v2's (size
    u16 + 2: HEADER 4)."""
    lfls = {name.upper(): os.path.join(dosdir, name)
            for name in os.listdir(dosdir) if name.upper().endswith(".LFL")}

    def rd(n):
        with open(lfls[f"{n:02d}.LFL"], "rb") as f:
            return bytes(b ^ 0xFF for b in f.read())
    d = rd(0)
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
    files, sounds = {}, {}
    for sid, (room, off) in enumerate(zip(*tabs[3])):
        if room in (0, 255) or f"{room:02d}.LFL" not in lfls:
            continue
        f = files.setdefault(room, rd(room))
        if off + 22 > len(f):
            continue
        size = struct.unpack_from("<H", f, off)[0]
        if size < 22 or off + size > len(f):
            continue
        sounds[sid] = f[off:off + size]
    return sounds


def load_sounds_v4(lec):
    """SCUMM v4 (The Secret of Monkey Island, EGA): each SO block's WA
    block (size u32 + 'WA': HEADER 6), numbered in file order from 1."""
    with open(lec, "rb") as f:
        d = bytes(b ^ 0x69 for b in f.read())
    sounds = {}

    def walk(p, end):
        while p + 6 <= end:
            size, tag = struct.unpack_from("<I2s", d, p)
            if size < 6 or p + size > end:
                return
            if tag == b"WA":
                sounds[len(sounds) + 1] = d[p:p + size]
            if tag in (b"LE", b"LF", b"SO"):
                walk(p + 6 + (2 if tag == b"LF" else 0), p + size)
            p += size
    walk(0, len(d))
    return sounds


def play(sounds, sid):
    """60 Hz ticks of the chip's state while sound sid plays, whether it
    played out, and where it loops (the tick whose whole player state comes
    round again: from there it repeats exactly), or None."""
    p = PlayerV2(sounds)
    p.start(sid)
    ticks, acc = [], 0
    seen = {}
    while p.playing(sid) and len(ticks) < MAX_TICKS:
        state = (acc, p.current_nr, p.next_nr, p.retaddr, tuple(tuple(c.a) for c in p.ch))
        if state in seen:
            return ticks, True, seen[state]
        seen[state] = len(ticks)
        acc += PLAYER_HZ
        while acc >= TICK_HZ:
            acc -= TICK_HZ
            try:
                p.tick()
            except (IndexError, struct.error):
                return ticks, False, None   # ran off its data: not a real sound
        ticks.append(p.chip())
    return ticks, True, None


# ---- SN76489 -> AY-3-8913 ---------------------------------------------------

def ay_volume(att):
    """SN76489 attenuation (2 dB a step, 15 off) -> AY amplitude (about 3 dB
    a step at the top, 0 off)."""
    if att >= 15:
        return 0
    return max(1, 15 - round(att * 2 / 3))


def ay_ticks(ticks):
    """The AY's 14 registers for each tick: tones A-C from voices 0-2, the
    noise voice on the quietest of the three (alone if one is free)."""
    out = []
    for t in ticks:
        regs = [0] * 14
        mixer = 0x3F                        # all off (bits set = off)
        vols = []
        for v in range(3):
            div, att = t[v]
            regs[2 * v] = div & 0xFF
            regs[2 * v + 1] = (div >> 8) & 0x0F
            vol = ay_volume(att) if div else 0
            vols.append(vol)
            if vol:
                mixer &= ~(1 << v)
        mode, rate, natt = t[3]
        nvol = ay_volume(natt)
        if nvol:
            np_ = 31 if rate == 3 and t[2][0] > 31 else (t[2][0] if rate == 3 else min(31, 16 << rate))
            regs[6] = max(1, np_)
            free = [v for v in range(3) if not vols[v]]
            v = free[-1] if free else min(range(3), key=lambda k: vols[k])
            if free:
                mixer |= 1 << v             # (noise alone there)
            mixer &= ~(8 << v)
            vols[v] = max(vols[v], nvol)
        regs[7] = mixer
        for v in range(3):
            regs[8 + v] = vols[v]
        out.append(regs)
    return out


def ay_stream(regs, priority, loop=None):
    """aymusic.py's stream: priority, flags, loop offset, then per tick the
    registers that changed (n pairs) or a run of quiet ticks; $FF ends (or
    goes back to the loop: every register written again there)."""
    body = bytearray()
    last = [None] * 14
    idle = 0
    loop_at = 0

    def flush():
        nonlocal idle
        while idle:
            k = min(idle, 127)
            body.append(0x80 + k)
            idle -= k
    for t, r in enumerate(regs):
        if t == loop:
            flush()
            loop_at = 4 + len(body)
            last = [None] * 14
        w = [(k, r[k]) for k in range(14) if r[k] != last[k]]
        if not w:
            idle += 1
            continue
        flush()
        for k in range(0, len(w), 14):
            part = w[k:k + 14]
            body.append(len(part))
            for reg, val in part:
                body += bytes((reg, val))
                last[reg] = val
    flush()
    if loop is None:
        body += bytes((3, 8, 0, 9, 0, 10, 0))  # (silent at the end)
    body.append(0xFF)
    return bytes((priority & 0xFF, 0 if loop is None else 1)) + struct.pack(">H", loop_at) + bytes(body)


# ---- a WAV, to hear it -------------------------------------------------------

def render_wav(ticks, path, rate=22050):
    lfsr = 0x4000
    phase = [0.0] * 4
    level = [1, 1, 1, 1]
    samples = bytearray()
    per_tick = rate / TICK_HZ
    acc = 0.0
    for t in ticks:
        acc += per_tick
        n = int(acc)
        acc -= n
        amp = [0 if t[v][1] >= 15 or t[v][0] == 0 else 10 ** (-t[v][1] / 10) for v in range(3)]
        freqs = [SN_CLOCK / (32 * t[v][0]) if t[v][0] else 0 for v in range(3)]
        mode, nrate, natt = t[3]
        namp = 0 if natt >= 15 else 10 ** (-natt / 10)
        nf = SN_CLOCK / (32 * (t[2][0] or 1)) if nrate == 3 else SN_CLOCK / (512 << nrate)
        for _ in range(n):
            s = 0.0
            for v in range(3):
                if amp[v] and freqs[v] < rate / 2:
                    phase[v] += freqs[v] / rate
                    if phase[v] >= 0.5:
                        phase[v] -= 0.5
                        level[v] = -level[v]
                    s += level[v] * amp[v]
            if namp:
                phase[3] += nf / rate
                while phase[3] >= 1:
                    phase[3] -= 1
                    bit = (lfsr ^ (lfsr >> 1)) & 1 if mode else lfsr & 1
                    lfsr = (lfsr >> 1) | (bit << 14)
                s += (1 if lfsr & 1 else -1) * namp
            samples += struct.pack("<h", int(max(-1, min(1, s / 4)) * 30000))
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(bytes(samples))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("dosdir", help="the DOS game's directory (00.LFL ...)")
    ap.add_argument("outdir")
    ap.add_argument("--wav", action="store_true", help="also NN.wav for each sound")
    ap.add_argument("--ids", help="only these sounds (comma-separated)")
    a = ap.parse_args()
    sounds = load_sounds(a.dosdir)
    ids = [int(x) for x in a.ids.split(",")] if a.ids else sorted(sounds)
    os.makedirs(a.outdir, exist_ok=True)
    meta = {}
    for sid in ids:
        if sid not in sounds:
            continue
        data = sounds[sid]
        ticks, ok, loop = play(sounds, sid)
        if not ok or not ticks:
            print(f"sound {sid}: not playable, skipped", file=sys.stderr)
            continue
        loops = loop is not None
        prio = data[HEADER]
        meta[sid] = {"priority": prio, "restartable": data[HEADER + 1], "ticks": len(ticks),
                     "loop": loop, "sn76489": ticks}
        stream = ay_stream(ay_ticks(ticks), prio, loop)
        with open(os.path.join(a.outdir, f"{sid:03d}.ay"), "wb") as f:
            f.write(stream)
        if a.wav:                           # (a loop: twice round)
            render_wav(ticks + (ticks[loop:] if loops else []), os.path.join(a.outdir, f"{sid:03d}.wav"))
        voices = sum(1 for v in range(4) if any((t[v][1] if v < 3 else t[3][2]) < 15 for t in ticks))
        print(f"sound {sid:3d}: {len(ticks) / TICK_HZ:6.1f} s, priority {prio:3d}, "
              f"{voices} voice(s){f', loops from {loop / TICK_HZ:.1f} s' if loops else ''}, "
              f"AY stream {len(stream)} bytes")
    with open(os.path.join(a.outdir, "sounds.json"), "w") as f:
        json.dump(meta, f)


if __name__ == "__main__":
    main()
