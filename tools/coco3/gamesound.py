#!/usr/bin/env python3
"""SPUTM-CoCo sound converter (milestone M9).

Turns every Amiga sound effect of Zak McKracken or Maniac Mansion into a
sound bank the CoCo 3 plays through its 6-bit DAC.

    gamesound.py ROOMDIR OUT.DAT [--rate HZ] [--wav DIR] [--report]
                 [--ids LIST] [--split BYTES]

ROOMDIR holds the room files from `gameconv.py extract ... --keep-sounds`.

Each Amiga sound carries its own 68000 player code. v2a_recipes.py (a port
of ScummVM's Amiga v2 player) knows what every one of them does; paula.py
plays it through a model of the Amiga's four sound channels and records
what happens on every 60 Hz tick. From that trace each effect becomes one
of two things:

  * a recording: the channels mixed down to one DAC stream at the CoCo
    rate, with an optional loop section for sounds that run until the game
    stops them. Used for real recordings and for anything short.
  * a script: one synth voice that plays a small waveform and changes its
    pitch and volume tick by tick, as the Amiga code does. Used for the
    long pitch sweeps and fades (the airplane, the tram, sirens), which
    would take hundreds of kilobytes as recordings.

Music tracks (eight in Zak, two in Maniac Mansion) are for a cartridge:
aymusic.py turns each into a stream of AY-3-8913 register writes for the
Tandy Speech/Sound Cartridge, and fmmusic.py into YM2413 FM writes for the
SuperSprite FM+. Both go in the bank; the CoCo plays the one that fits the
cartridge it finds.

SOUNDS.DAT layout (big-endian, for the 6809):
    "SN", version 2, rate (u16), entry count (u8 = 120)
    120 entries of 4 bytes: offset (u24, from file start; 0 = no sound),
      kind (u8: 0 none, 1 effect script, 2 music)
    scripts and music, then sample data
A music entry points to: priority (u8), AY stream offset (u24), FM stream
offset (u24), DAC script offset (u24); any offset may be 0 when there is
no such version. The DAC version, for CoCos with neither music cartridge,
is a four-voice MIX script playing the Amiga instrument samples, made only
for the tracks named with --dac-music (the intros, by default).

Every effect has a script, recordings included. A script starts with its
priority byte, then commands run on each 60 Hz tick until a WAIT:
    01 off24 len16 loop16   PLAY: start the voice on the sample at bank
                            offset `off`, `len` bytes long, looping back to
                            byte `loop` at the end (FFFF = stop at the end)
    02 step16               RATE: source bytes per output sample, 8.8 fixed
    03 vol                  VOL: 0-31
    04 n                    WAIT n ticks (1-255)
    05                      STOP the voice (silence, script keeps running)
    06 off16                JUMP to script offset `off` (from script start)
    07 n                    VOICE: PLAY, RATE, VOL and STOP now act on voice
                            n (0-3); voice 0 is the effect voice
    08                      MIX: mix all four voices in software (music on
                            the DAC; uses most of the CPU while it plays)
    00                      END: a looping voice stops now, a one-shot
                            sample plays to its end; then the sound is over
RATE and VOL apply to the next PLAY and to the voice already playing.
A voice at rate 01.00 and volume 31 is copied straight to the DAC; any
other rate or volume goes through the synth loop, which needs the sample
to sit in two consecutive 8K blocks (the converter lays samples out so
it does).

Sample bytes are ready for the DAC at $FF20: a 6-bit value in bits 7-2,
bit 1 (RS-232 out) set.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import argparse
import os
import struct
import sys
import wave

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aymusic  # noqa: E402
import fmmusic  # noqa: E402
import paula  # noqa: E402
import gameconv  # noqa: E402
import v2a_recipes  # noqa: E402

DEFAULT_RATE = 5966          # GIME timer: 3,579,545 Hz / 600
NUM_SOUNDS = 120
VERSION = 2
HEADER = 6 + NUM_SOUNDS * 4
BLOCK = 0x2000

PCM_MAX = 12000              # recordings up to ~2 s are kept as recordings
LOOP_MIN = 3000              # shortest loop section for a steady sound
LOOP_FREE = 12000            # loop section for a sound that never repeats
LOSSY_OVER = 16000           # recordings longer than this become one voice if they can
XFADE = 200                  # samples cross-faded at a loop seam
DETUNE = 0.05                # channels this close in pitch count as one voice

KIND_NONE, KIND_EFFECT, KIND_MUSIC = 0, 1, 2
KIND_PCJR_EFFECT = 4    # an effect as the DOS version's PCjr resource (no DAC)
OP_END, OP_PLAY, OP_RATE, OP_VOL, OP_WAIT, OP_STOP, OP_JUMP, OP_VOICE, OP_MIX = range(9)
MIX_VOICES = 4
NO_LOOP = 0xFFFF
UNIT = 0x100                 # RATE for one source byte per output sample
FULL = 31                    # VOL for full volume


# ---- DAC bytes ---------------------------------------------------------------

def to_dac(x):
    """Float samples (+-128 full scale) to DAC bytes."""
    v = np.clip(np.round((np.asarray(x, dtype=np.float64) + 128.0) / 4.0), 0, 63).astype(np.uint8)
    return bytes((v << 2) | 2)


def dac_to_float(b):
    return (np.frombuffer(b, dtype=np.uint8) >> 2).astype(np.float64) * 4.0 - 126.0


def vol5(v):
    """Paula volume 0-255 to the CoCo's 0-31."""
    return max(0, min(FULL, int(round(v * FULL / 255.0))))


# ---- Recordings --------------------------------------------------------------

def trim(x, floor=1.0):
    loud = np.nonzero(np.abs(x) > floor)[0]
    return x[:loud[-1] + 1] if len(loud) else x[:1]


def loop_seam(x, loop_start):
    """Cross-fade the end of x into the samples before loop_start."""
    x = x.copy()
    n = min(XFADE, loop_start, (len(x) - loop_start) // 4)
    if n > 0:
        a = (np.arange(n) + 1) / (n + 1)
        x[-n:] = x[-n:] * (1 - a) + x[loop_start - n:loop_start] * a
    return x


def recording(tr):
    """(samples, loop_start or None) for a trace kept as a recording."""
    if tr.ended:
        return trim(tr.samples), None
    ts = tr.tick_start
    if tr.repeat:
        t0, p = tr.repeat
        k = max(1, -(-LOOP_MIN // max(1, ts[t0 + p] - ts[t0]))) if p > 1 else None
        if p == 1:
            # steady: a fixed-length loop after a short run-in for the cross-fade
            start = ts[t0] + XFADE
            length = LOOP_MIN
        else:
            t1 = t0 + 1
            while ts[t1] - ts[t0] < XFADE:
                t1 += p
            start = ts[t1]
            length = ts[t1 + k * p] - ts[t1]
    else:
        start, length = ts[min(len(ts) - 1, 60)], LOOP_FREE
    x = tr.samples[:start + length]
    return loop_seam(x, start), start


def recording_size(tr):
    x, _ = recording(tr)
    return len(x)


# ---- Scripts -----------------------------------------------------------------

def single_voice(tr, lossy=False):
    """Per tick, the one source playing (or None), if the sound has one voice.

    Channels that play the same sample together (the Amiga's stereo pairs,
    detuned a little for a chorus) count as one voice: the loudest channel's
    pitch, the channels' volumes added. Returns None when two different
    samples play at once, or (unless lossy) when the copies are further
    apart in pitch than DETUNE; lossy keeps just the loudest copy's pitch,
    for long effects that would otherwise be large recordings.
    """
    ticks = []
    for st in tr.states:
        if not st:
            ticks.append(None)
            continue
        keys = {v[0] for v in st.values()}
        if len(keys) > 1:
            return None
        chans = sorted(st.values(), key=lambda v: -v[3])
        rates = [v[2] for v in chans if v[3]]
        if rates and max(rates) > min(rates) * (1 + DETUNE) and not lossy:
            return None
        key, data, rate, _vol, ls, le, _fresh = chans[0]
        vol = min(255, sum(v[3] for v in chans))
        fresh = any(v[6] for v in chans)
        ticks.append((key, data, rate, vol, ls, le, fresh))
    return ticks


class Sample:
    """A sample a script plays, in the form the CoCo plays it."""

    def __init__(self, data, looped):
        self.data = data            # DAC bytes
        self.looped = looped        # loop byte offset or NO_LOOP
        self.window = False         # must sit in two consecutive 8K blocks
        self.offset = None


def resample(src, src_rate, out_rate, loop_start=None, loop_end=None):
    """Box-filtered resample of signed bytes, keeping a loop if there is one."""
    ch = paula.Channel(src, src_rate, 256, loop_start or 0, loop_end or 0)
    if loop_start is not None and loop_start != loop_end:
        # a whole number of loop passes that comes out close to a whole
        # number of output samples, so the pitch stays right
        per = (loop_end - loop_start) * out_rate / src_rate
        best = None
        for k in range(1, 400):
            body = k * per
            if body < 48:
                continue
            err = abs(body - round(body)) / body
            if best is None or err < best[0] - 1e-9:
                best = (err, k)
            if err < 0.0005 or body > 4000:
                break
        k = best[1]
        body = int(round(k * per))
        head = int(round(loop_start * out_rate / src_rate))
        # render head + k passes at the rate that makes them exactly `body` long
        adj = src_rate * (k * per) / body
        ch = paula.Channel(src, adj, 256, loop_start, loop_end)
        x, _ = ch.render(head + body, out_rate)
        return x, head
    n = max(1, int(len(src) * out_rate / src_rate))
    x, _ = ch.render(n, out_rate)
    return x, None


def bandlimit(src, ls, le, max_step):
    """Low-pass a looped waveform for the highest rate it is played at."""
    x = np.frombuffer(src, dtype=np.int8).astype(np.float64)
    if max_step <= 1.0 or le - ls < 4:
        return x
    loop = x[ls:le]
    spec = np.fft.rfft(loop)
    keep = int(len(loop) / (2.0 * max_step))
    spec[keep + 1:] = 0
    x = x.copy()
    x[ls:le] = np.fft.irfft(spec, len(loop))
    return x


class Script:
    kind = KIND_EFFECT

    def __init__(self, priority):
        self.code = bytearray([priority])
        self.fixups = []            # (code offset, Sample) for PLAY's u24

    def op(self, *b):
        if b and b[0] == OP_JUMP:
            self.looped = True        # plays until stopped
        self.code += bytes(b)

    def play(self, smp):
        self.fixups.append((len(self.code) + 1, smp))
        loop = smp.looped
        self.code += bytes([OP_PLAY, 0, 0, 0]) + struct.pack(">HH", len(smp.data), loop)

    def wait(self, n):
        while n > 0:
            k = min(255, n)
            self.op(OP_WAIT, k)
            n -= k


class Stream:
    """A music stream (aymusic.py format); read byte by byte, so it may
    straddle blocks."""
    kind = KIND_MUSIC

    def __init__(self, data):
        self.code = bytearray(data)
        self.fixups = []


class Music:
    """A music entry: priority and where its AY, FM, DAC, SID and PCjr
    versions are (16 bytes: priority, then a u24 bank address each, 0 for
    none). The PCjr one is the DOS version's own resource, played by the
    CoCo as it is (pcjr_player.asm: on the Speech/Sound Cartridge)."""
    kind = KIND_MUSIC

    def __init__(self, priority, ay, fm, dac=None, sid=None, pcjr=None):
        self.code = bytearray(16)
        self.code[0] = priority
        self.fixups = [(at, v) for at, v in ((1, ay), (4, fm), (7, dac), (10, sid), (13, pcjr)) if v]
        self.parts = [v for v in (ay, fm, dac, sid, pcjr) if v]


def dac_music_script(resource, out_rate):
    """A four-voice MIX script that plays a music track on the DAC with the
    Amiga's own instrument samples. Returns (Script, [Sample], description)."""
    name, sound = v2a_recipes.identify(resource)
    length = aymusic.loop_ticks(sound, resource)
    looped = sound.looped
    ticks = length + 1 if looped else aymusic.MAX_TICKS
    states, samples = aymusic.trace_track(sound, resource, ticks)
    vmax = max((v[2] for st in states for v in st.values()), default=1) or 1
    smps = {}
    for key, (data, (ls, le)) in samples.items():
        smp = Sample(to_dac(np.frombuffer(data, dtype=np.int8).astype(np.float64)),
                     ls if le - ls > 2 else NO_LOOP)
        smp.window = True
        if len(smp.data) > 2 * BLOCK - BLOCK // 4:
            raise ValueError("instrument sample too long for the mixer")
        smps[key] = smp
    s = Script(resource[4])
    s.op(OP_MIX)
    now = [None] * MIX_VOICES          # (key, step, vol) per voice
    wait = 0
    loop_pc = None

    def flush():
        nonlocal wait
        s.wait(wait)
        wait = 0

    for t, st in enumerate(states):
        if looped and t == 1:
            flush()
            loop_pc = len(s.code)
            now = [("?",)] * MIX_VOICES   # write every voice in full
        cmds = []
        for ch in range(MIX_VOICES):
            v = st.get(ch)
            if v is None:
                if now[ch] is not None:
                    cmds.append((ch, [(OP_STOP,)]))
                    now[ch] = None
                continue
            key, rate, vol, age = v
            step = min(0xFFFF, int(round(rate * 256.0 / out_rate)))
            v5 = max(0, min(FULL, int(round(FULL * vol / vmax))))
            prev = now[ch] or (None, None, None)
            ops = []
            if step != prev[1] if len(prev) > 1 else True:
                ops.append((OP_RATE, step >> 8, step & 0xFF))
            if v5 != prev[2] if len(prev) > 2 else True:
                ops.append((OP_VOL, v5))
            play = age == 0 or prev[0] != key
            if ops or play:
                cmds.append((ch, ops + ([("play", key)] if play else [])))
            now[ch] = (key, step, v5)
        if cmds:
            flush()
            for ch, ops in cmds:
                s.op(OP_VOICE, ch)
                for o in ops:
                    if o[0] == "play":
                        s.play(smps[o[1]])
                    else:
                        s.op(*o)
        wait += 1
    flush()
    if looped:
        s.op(OP_JUMP, *struct.pack(">H", loop_pc))
    else:
        s.op(OP_END)
    size = len(s.code) + sum(len(m.data) for m in smps.values())
    return s, list(smps.values()), f"DAC version {size} bytes"


def script_for_recording(priority, x, loop_start):
    s = Script(priority)
    smp = Sample(to_dac(x), NO_LOOP if loop_start is None else loop_start)
    s.play(smp)
    if loop_start is None:
        s.op(OP_END)
    else:
        s.op(OP_WAIT, 255)
        s.op(OP_JUMP, *struct.pack(">H", len(s.code) - 2))
    return s, [smp]


def script_for_voice(priority, tr, ticks, out_rate):
    """A synth-voice script that follows the trace tick by tick."""
    # how each source is played over the whole sound
    uses = {}
    for t in ticks:
        if t:
            key, data, rate, vol, ls, le, _ = t
            u = uses.setdefault(key, dict(data=data, ls=ls, le=le, rates=set(), vols=set()))
            u["rates"].add(rate)
            u["vols"].add(vol)
    samples = {}
    fixed_rate = {}
    for key, u in uses.items():
        looped = u["ls"] != u["le"]
        if len(u["rates"]) == 1:
            # one rate: resample to the CoCo rate once, play at rate 1.00
            rate = next(iter(u["rates"]))
            x, head = resample(u["data"], rate, out_rate, u["ls"] if looped else None, u["le"] if looped else None)
            smp = Sample(to_dac(x), head if looped else NO_LOOP)
            fixed_rate[key] = True
        else:
            max_step = max(u["rates"]) / out_rate
            x = bandlimit(u["data"], u["ls"], u["le"], max_step) if looped else \
                np.frombuffer(u["data"], dtype=np.int8).astype(np.float64)
            smp = Sample(to_dac(x), u["ls"] if looped else NO_LOOP)
            fixed_rate[key] = False
        smp.window = len(u["rates"]) > 1 or len(u["vols"]) > 1 or vol5(next(iter(u["vols"]))) != FULL
        samples[key] = smp

    s = Script(priority)
    rate_now, vol_now, playing = None, None, None
    tick_pos = []                   # script offset at the start of each tick
    wait = 0
    repeat = tr.repeat if not tr.ended else None

    def flush():
        nonlocal wait
        s.wait(wait)
        wait = 0

    for i, t in enumerate(ticks):
        if repeat and i == repeat[0] + 1:
            flush()
        tick_pos.append(len(s.code))
        if t is None:
            if playing is not None:
                flush()
                s.op(OP_STOP)
                playing = None
            wait += 1
            continue
        key, data, rate, vol, ls, le, fresh = t
        step = UNIT if fixed_rate[key] else min(0xFFFF, int(round(rate * 256.0 / out_rate)))
        v = vol5(vol)
        changes = []
        if step != rate_now:
            changes.append((OP_RATE, *struct.pack(">H", step)))
            rate_now = step
        if v != vol_now:
            changes.append((OP_VOL, v))
            vol_now = v
        restart = fresh or playing != key
        if changes or restart:
            flush()
            tick_pos[-1] = len(s.code)
            for c in changes:
                s.op(*c)
            if restart:
                s.play(samples[key])
                playing = key
        wait += 1
        if repeat and i == repeat[0] + repeat[1]:
            # state now equals the state at tick repeat[0]: loop back
            flush()
            s.op(OP_JUMP, *struct.pack(">H", tick_pos[repeat[0] + 1]))
            break
    else:
        flush()
        s.op(OP_END)
    return s, list(samples.values())


# ---- The bank ----------------------------------------------------------------

def load_rooms(room_dir):
    """Every NN.LFL in the directory (Zak has rooms up to 59, Maniac Mansion 53)."""
    rooms = {}
    for r in range(100):
        path = os.path.join(room_dir, f"{r:02d}.LFL")
        if os.path.exists(path):
            with open(path, "rb") as f:
                rooms[r] = f.read()
    if 0 not in rooms:
        raise SystemExit(f"{room_dir}: no 00.LFL index")
    return rooms


def stray(spans, off):
    """True when `off` starts inside another resource (a stray index entry)."""
    for o, size, _kind, _rid in spans:
        if size and o < off < o + size:
            return True
    return False


def sound_resources(rooms):
    """Yield (sound id, room, offset, resource bytes) for every sound in the index."""
    table = gameconv.parse_index(rooms[0])["tables"]["sound"]
    spans = {}
    for sid in range(min(NUM_SOUNDS, table["count"])):
        room, off = table["room"][sid], table["offset"][sid]
        if room in gameconv.NO_ROOM or room not in rooms:
            continue
        data = rooms[room]
        if off + 10 > len(data):
            continue
        if room not in spans:
            spans[room] = gameconv.top_spans(data, gameconv.parse_index(rooms[0]), room)
        if stray(spans[room], off):
            yield sid, room, off, b""
            continue
        size = struct.unpack_from("<H", data, off)[0]
        yield sid, room, off, data[off:off + size]


def texture_shape(st):
    """What the channels are doing in one tick, apart from the overall volume."""
    g = max((v[3] for v in st.values()), default=0)
    return g, tuple(sorted((cid, v[0], v[2], v[4], v[5], v[6], round(v[3] / g, 2) if g else 0)
                           for cid, v in st.items()))


def periodic_texture(tr, max_period=64):
    """If the channels repeat a pattern every p ticks from the start, with only
    their overall volume changing, return (p, gain per tick).

    Covers held chords and drones that fade (p = 1) and repeating beeps
    under a volume ramp: they become a short looped recording of one or
    more periods plus a volume envelope.
    """
    if not tr.states:
        return None
    shapes = [texture_shape(st) for st in tr.states]
    gains = [g for g, _ in shapes]
    gmax = max(gains)
    if not gmax:
        return None
    sh = [x for _, x in shapes]
    for p in range(1, max_period + 1):
        if len(sh) <= p:
            break
        # tick 0 may differ (channels starting); the pattern holds from tick 1
        if all(sh[t] == sh[t + p] for t in range(1, len(sh) - p)):
            if p == 1 and any(v[5] for v in sh[1]):
                return None
            if p == 1 and any(v[3] == v[4] for v in sh[1]):
                return None             # a one-shot sample, not a drone
            return p, [g / gmax for g in gains]
    return None


def replay(tr, first, count, out_rate, gain_to_full):
    """Re-mix ticks [first, first+count) of a trace with every tick at full gain."""
    mix = paula.Mixer(out_rate)
    if first > 0:
        for cid, v in tr.states[first - 1].items():
            pass
    out = []
    prev = tr.states[first - 1] if first > 0 else {}
    for t in range(first, first + count):
        st = tr.states[t]
        for cid in list(mix.chans):
            if cid not in st:
                mix.stop(cid)
        for cid, (key, data, r, v, ls, le, fresh) in st.items():
            vol = min(255, int(round(v * gain_to_full[t])))
            if fresh or cid not in mix.chans or (cid in prev and prev[cid][0] != key):
                mix.start(cid, data, len(data), r, vol, ls, le)
            mix.set_freq(cid, r)
            mix.set_vol(cid, vol)
        prev = st
        out.append(mix.render_tick(tr.tick_start[t + 1] - tr.tick_start[t]))
    return np.concatenate(out)


def texture_script(priority, tr, p, gains, out_rate):
    """One looped recording of the repeating pattern, and a volume envelope."""
    full = [1.0 / g if g else 0.0 for g in gains]
    step = UNIT
    st = tr.states[1] if len(tr.states) > 1 else tr.states[0]
    if p == 1 and len(st) == 1:
        # a single steady waveform: its own loop, resampled to an exact length
        key, data, r, v, ls, le, _ = next(iter(st.values()))
        if r < out_rate / 1.5:
            # a low-rate sample: smaller played back slower than resampled
            smp = Sample(to_dac(np.frombuffer(data, dtype=np.int8).astype(np.float64) * v / 256.0), ls)
            step = int(round(r * 256.0 / out_rate))
        else:
            x, head = resample(data, r, out_rate, ls, le)
            smp = Sample(to_dac(x * v / 256.0), head)
    elif p == 1:
        mix = paula.Mixer(out_rate)
        g = max(gains)
        for cid, (key, data, r, v, ls, le, _f) in st.items():
            mix.start(cid, data, len(data), r, min(255, int(round(v / gains[1]))) if gains[1] else v, ls, le)
        x = mix.render_tick(LOOP_MIN + XFADE)
        x = loop_seam(np.clip(x, -127, 127), XFADE)
        smp = Sample(to_dac(x), XFADE)
    else:
        k = max(1, -(-LOOP_MIN // max(1, tr.tick_start[1 + p] - tr.tick_start[1])))
        k = min(k, max(1, (len(tr.states) - 1) // p))
        body = replay(tr, 1, k * p, out_rate, full)
        head = replay(tr, 0, 1, out_rate, full)
        x = np.clip(np.concatenate([head, body]), -127, 127)
        smp = Sample(to_dac(x), len(head))
    s = Script(priority)
    if step != UNIT:
        s.op(OP_RATE, *struct.pack(">H", step))
    smp.window = step != UNIT or any(vol5(255 * g) != FULL for g in gains)
    vol_now = None
    wait = 0
    steady_from = None
    if not tr.ended and tr.repeat:
        t0 = tr.repeat[0]
        if all(abs(g - gains[t0]) < 1e-9 for g in gains[t0:]):
            steady_from = max(t0, 1)
    for i, g in enumerate(gains):
        v = vol5(255 * g)
        if v != vol_now:
            s.wait(wait)
            wait = 0
            s.op(OP_VOL, v)
            vol_now = v
        if i == 0:
            s.play(smp)
        wait += 1
        if steady_from is not None and i >= steady_from:
            break
    if tr.ended:
        s.wait(wait)
        s.op(OP_END)
    else:
        s.wait(wait)
        here = len(s.code)
        s.op(OP_WAIT, 255)
        s.op(OP_JUMP, *struct.pack(">H", here))
    return s, [smp]


WITH_FM = True     # --no-fm leaves the SuperSprite FM versions out (offset 0)
WITH_AY = True     # --no-ay leaves the AY-3-8913 versions out (offset 0)
WITH_DAC = True    # --no-dac: effects as their PCjr versions (PcjrEffect), or none
PCJR = {}          # sound id -> the DOS version's PCjr resource (--pcjr)


def convert_effect(resource, rate, dac_music=False, sid=None):
    """Return (Script, [Sample], how) for one effect, or (None, None, reason).
    For a music track, dac_music adds the DAC version; PCJR[sid], the DOS
    version's resource, its PCjr version."""
    name, sound = v2a_recipes.identify(resource)
    if sound is None:
        return None, None, "no player recipe (broken index entry)"
    if name == "Music":
        ay, _frames, ay_desc = aymusic.convert_track(resource) if WITH_AY else (None, 0, "no AY version")
        fm, fm_desc = fmmusic.convert_track(resource) if WITH_FM else (None, "no FM version")
        dac, smps, dac_desc = dac_music_script(resource, rate) if dac_music else (None, [], "no DAC version")
        pc = PCJR.get(sid) if WITH_AY else None
        pc_desc = f"PCjr version {len(pc)} bytes" if pc else "no PCjr version"
        return (Music(resource[4], Stream(ay) if ay is not None else None,
                      Stream(fm) if fm is not None else None, dac, None,
                      Stream(pc) if pc else None),
                smps, f"{ay_desc}; {fm_desc}; {dac_desc}; {pc_desc}")
    priority = resource[4]
    if not WITH_DAC:
        pc = PCJR.get(sid)
        if not pc:
            return None, None, f"{name}: no DAC sound, and no PCjr version"
        return PcjrEffect(priority, Stream(pc)), [], f"{name}: PCjr version {len(pc)} bytes"
    tr = paula.trace(sound, resource, rate)
    pt = periodic_texture(tr)
    if pt and recording_size(tr) > LOOP_MIN + XFADE:
        s, smps = texture_script(priority, tr, pt[0], pt[1], rate)
        return s, smps, f"{name}: loop of {pt[0]} tick(s) {len(smps[0].data)} bytes, script {len(s.code)} bytes"
    rec = recording_size(tr)
    ticks = single_voice(tr)
    if ticks is None and rec > LOSSY_OVER:
        ticks = single_voice(tr, lossy=True)
    if rec > PCM_MAX and ticks is not None:
        s, smps = script_for_voice(priority, tr, ticks, rate)
        size = sum(len(m.data) for m in smps)
        lossy = single_voice(tr) is None
        if len(s.code) + size < (rec / 2 if lossy else rec):
            return s, smps, f"{name}: script {len(s.code)} bytes, samples {size} bytes"
    x, loop = recording(tr)
    s, smps = script_for_recording(priority, x, loop)
    return s, smps, f"{name}: recording {len(x)} bytes" + (" looped" if loop is not None else "")


def layout(scripts, samples):
    """Place scripts and samples; returns the total size. Synth samples never
    straddle more than the two blocks the player maps for them."""
    pos = HEADER
    for s in scripts:
        s.offset = pos
        pos += len(s.code)
    # synth samples first (they must fit two blocks), longest first
    for smp in sorted(samples, key=lambda m: (not m.window, -len(m.data))):
        if smp.window:
            if len(smp.data) > 2 * BLOCK:
                raise ValueError("a synth sample is longer than 16K")
            if pos % BLOCK + len(smp.data) > 2 * BLOCK:
                pos = (pos // BLOCK + 1) * BLOCK
        smp.offset = pos
        pos += len(smp.data)
    return pos


class PcjrEffect:
    """An effect for a CoCo without DAC sound (WITH_DAC false): priority,
    then where the DOS version's PCjr resource is (u24), played by
    pcjr_player.asm on the Games Master Cartridge or the Speech/Sound
    Cartridge, one sound at a time as ScummVM's Player_V2."""
    kind = KIND_PCJR_EFFECT

    def __init__(self, priority, pcjr):
        self.code = bytearray(4)
        self.code[0] = priority
        self.fixups = [(1, pcjr)]
        self.parts = [pcjr]


def build(room_dir, rate, ids=None, rooms=None, dac_music=()):
    """Build a bank of every effect, or only the sound ids in `ids`; music
    ids in dac_music also get a DAC version."""
    rooms = rooms or load_rooms(room_dir)
    entries = [None] * NUM_SOUNDS
    report = {}
    done = {}
    scripts, samples = [], []
    for sid, room, off, res in sound_resources(rooms):
        if ids is not None and sid not in ids:
            continue
        if len(res) < 10:
            report[sid] = "stray index entry"
            continue
        if (room, off) in done:
            entries[sid] = done[(room, off)]
            report[sid] = f"same as sound {done[(room, off)][1]}"
            continue
        s, smps, how = convert_effect(res, rate, sid in dac_music, sid)
        report[sid] = how
        if s is None:
            continue
        scripts.append(s)
        scripts += getattr(s, "parts", [])
        samples += smps
        entries[sid] = (s, sid)
        done[(room, off)] = (s, sid)

    return assemble(entries, scripts, samples, rate), entries, report


def assemble(entries, scripts, samples, rate):
    """Lay out scripts and samples and write the bank. entries[sid] is
    (Script, ...) or None."""
    size = layout(scripts, samples)
    out = bytearray(size)
    out[0:6] = b"SN" + bytes([VERSION]) + struct.pack(">H", rate) + bytes([NUM_SOUNDS])
    for sid, e in enumerate(entries):
        if e:
            off = e[0].offset
            out[6 + sid * 4:10 + sid * 4] = bytes([off >> 16, (off >> 8) & 0xFF, off & 0xFF, e[0].kind])
    for s in scripts:
        for at, smp in s.fixups:
            s.code[at:at + 3] = bytes([smp.offset >> 16, (smp.offset >> 8) & 0xFF, smp.offset & 0xFF])
        out[s.offset:s.offset + len(s.code)] = s.code
    for smp in samples:
        out[smp.offset:smp.offset + len(smp.data)] = smp.data
    return bytes(out)


KIND_LOOPED_EFFECT = 3              # single_bank only: see sound.c


def single_bank(rooms, sid, rate=DEFAULT_RATE):
    """A bank holding one sound as entry 0, or None: how the engine stores
    each sound on the game disks (mkgamedisks.py), loading it to play. The
    header has one entry, so offsets start right after it; the bank is
    loaded on a block boundary, as synth samples need."""
    global HEADER
    _bank, entries, _report = build(None, rate, {sid}, rooms)
    if not entries[sid]:
        return None
    script = entries[sid][0]
    scripts = [script] + getattr(script, "parts", [])
    samples = []
    for sc in scripts:
        for _at, smp in sc.fixups:
            if not hasattr(smp, "code") and all(smp is not x for x in samples):
                samples.append(smp)
    saved = HEADER
    HEADER = 6 + 4
    try:
        bank = bytearray(assemble([entries[sid]], scripts, samples, rate))
    finally:
        HEADER = saved
    bank[5] = 1                       # one entry
    if bank[9] == 1 and getattr(script, "looped", False):
        bank[9] = KIND_LOOPED_EFFECT  # an effect that plays until stopped
    return bytes(bank)


# ---- Playing a bank back (previews and tests) --------------------------------

def voltab_level(i, vol):
    """The CoCo's volume table: 6-bit level i at volume 0-31."""
    q = abs(i - 32) * vol // 31
    return 32 + q if i >= 32 else 32 - q


def mix_level(i, vol):
    """One voice's share of the mix: 6-bit level i at volume 0-31, signed,
    half the single-voice swing so four voices fit."""
    q = abs(i - 32) * vol // 62
    return q if i >= 32 else -q


def script_at(bank, sid):
    """Offset of a sound's script: an effect's, or a music entry's DAC version."""
    off = int.from_bytes(bank[6 + sid * 4:9 + sid * 4], "big")
    kind = bank[9 + sid * 4]
    if not off:
        return None
    if kind == KIND_MUSIC:
        dac = int.from_bytes(bank[off + 7:off + 10], "big")
        return dac or None
    return off if kind == KIND_EFFECT else None


def play_script(bank, sid, rate, max_ticks=3600):
    """Run a sound's script the way the CoCo does; returns DAC bytes.

    Generates a fixed rate/60 samples per tick, so the timing of script
    changes differs a little from the CoCo (which fills on demand), but a
    voice whose rate and volume don't change plays exactly the same bytes.
    """
    off = script_at(bank, sid)
    if off is None:
        return b""
    pc = off + 1
    voices = [dict(step=UNIT, vol=FULL, smp=None) for _ in range(MIX_VOICES)]
    cur = voices[0]
    mix = False
    out = bytearray()
    acc = 0.0
    wait = 0
    ended = False
    for _ in range(max_ticks):
        while wait == 0 and not ended:
            op = bank[pc]
            if op == OP_PLAY:
                start = int.from_bytes(bank[pc + 1:pc + 4], "big")
                length, loop = struct.unpack_from(">HH", bank, pc + 4)
                cur["smp"] = [start, length, loop, 0, 0]
                pc += 8
            elif op == OP_RATE:
                cur["step"] = struct.unpack_from(">H", bank, pc + 1)[0]
                pc += 3
            elif op == OP_VOL:
                cur["vol"] = bank[pc + 1]
                pc += 2
            elif op == OP_WAIT:
                wait = bank[pc + 1]
                pc += 2
            elif op == OP_STOP:
                cur["smp"] = None
                pc += 1
            elif op == OP_JUMP:
                pc = off + struct.unpack_from(">H", bank, pc + 1)[0]
            elif op == OP_VOICE:
                cur = voices[bank[pc + 1]]
                pc += 2
            elif op == OP_MIX:
                mix = True
                pc += 1
            else:
                ended = True
                for v in (voices if mix else voices[:1]):
                    if v["smp"] is not None and (mix or v["smp"][2] != NO_LOOP):
                        v["smp"] = None
        acc += rate / 60.0
        n = int(acc)
        acc -= n
        for _i in range(n):
            active = [v for v in (voices if mix else voices[:1]) if v["smp"] is not None]
            if not active:
                if ended:
                    break
                out.append(0x82)
                continue
            total = 0
            for v in active:
                start, length, loop, pos, frac = v["smp"]
                b = bank[start + pos] >> 2
                if mix:
                    total += mix_level(b, v["vol"])
                else:
                    total = voltab_level(b, v["vol"])
                step = v["step"]
                frac += step & 0xFF
                pos += (step >> 8) + (frac >> 8)
                frac &= 0xFF
                if pos >= length:
                    if loop == NO_LOOP:
                        v["smp"] = None
                        continue
                    pos -= length - loop
                v["smp"][3], v["smp"][4] = pos, frac
            level = max(0, min(63, total + 32)) if mix else total
            out.append((level << 2) | 2)
        if ended and all(v["smp"] is None for v in voices):
            break
        if wait:
            wait -= 1
    return bytes(out)


def split_banks(args, rooms, ids):
    """Pack the effects, in id order, into banks of at most args.split bytes."""
    _bank, entries, _report = build(args.room_dir, args.rate, ids, rooms, args.dac)
    wanted = [sid for sid, e in enumerate(entries) if e]
    stem, ext = os.path.splitext(args.out)
    parts, cur = [], []
    for sid in wanted:
        trial = cur + [sid]
        size = len(build(args.room_dir, args.rate, set(trial), rooms, args.dac)[0])
        if size > args.split and cur:
            parts.append(cur)
            cur = [sid]
        else:
            cur = trial
    if cur:
        parts.append(cur)
    for n, part in enumerate(parts):
        bank, entries, _ = build(args.room_dir, args.rate, set(part), rooms, args.dac)
        name = f"{stem}{chr(ord('A') + n)}{ext}"
        with open(name, "wb") as f:
            f.write(bank)
        print(f"{name}: {len(bank):,} bytes, sounds {part[0]}-{part[-1]} ({len(part)} ids)")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("room_dir")
    ap.add_argument("out")
    ap.add_argument("--rate", type=int, default=DEFAULT_RATE)
    ap.add_argument("--wav", metavar="DIR", help="also write each effect, played from the bank, as a WAV")
    ap.add_argument("--report", action="store_true", help="say how each sound was converted")
    ap.add_argument("--ids", help="only these sound ids (comma-separated, ranges as 3-9)")
    ap.add_argument("--dac-music", default="", metavar="IDS",
                    help="music ids that also get a DAC version, for CoCos without a music cartridge")
    ap.add_argument("--split", type=int, metavar="BYTES",
                    help="write several banks of at most BYTES each (OUT gets A, B, ... before .DAT)")
    ap.add_argument("--no-fm", action="store_true",
                    help="leave out the SuperSprite FM versions of the music (SUPERSPRITE_VM=0)")
    ap.add_argument("--no-ay", action="store_true",
                    help="leave out the AY-3-8913 versions of the music (SSC_MUSIC=0)")
    args = ap.parse_args()
    global WITH_FM, WITH_AY
    WITH_FM = not args.no_fm
    WITH_AY = not args.no_ay

    ids = None
    if args.ids:
        ids = set()
        for part in args.ids.split(","):
            a, _, b = part.partition("-")
            ids.update(range(int(a), int(b or a) + 1))
    rooms = load_rooms(args.room_dir)
    args.dac = {int(x) for x in args.dac_music.split(",") if x}
    if args.split:
        return split_banks(args, rooms, ids)
    bank, entries, report = build(args.room_dir, args.rate, ids, rooms, args.dac)
    with open(args.out, "wb") as f:
        f.write(bank)

    if args.wav:
        os.makedirs(args.wav, exist_ok=True)
        for sid, e in enumerate(entries):
            if e is None:
                continue
            pcm = play_script(bank, sid, args.rate, max_ticks=600)
            with wave.open(os.path.join(args.wav, f"sound{sid:03d}.wav"), "wb") as w:
                w.setnchannels(1)
                w.setsampwidth(1)
                w.setframerate(args.rate)
                w.writeframes(bytes(b & 0xFC for b in pcm))

    have = sum(1 for e in entries if e)
    print(f"{args.out}: {len(bank):,} bytes, {have} sound ids, {args.rate} Hz")
    if args.report:
        for sid in sorted(report):
            print(f"  {sid:3d}  {report[sid]}")
    else:
        left = {}
        for sid, why in report.items():
            if not entries[sid] and not why.startswith("same"):
                left.setdefault(why, []).append(sid)
        for why, ids in left.items():
            print(f"  not in the bank ({why}): {', '.join(map(str, ids))}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
