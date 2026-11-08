#!/usr/bin/env python3
"""SPUTM-CoCo music converter: Amiga music tracks to AY-3-8913 register streams.

The Tandy Speech/Sound Cartridge has an AY-3-8913 sound chip: three square-
wave tone channels and one noise generator, clocked at 1.789773 MHz. The
Amiga music tracks of Zak McKracken and Maniac Mansion are note lists for
four sample channels (v2a_recipes.Music). This module plays a track through
that player, looks at each instrument's sample to find its pitch (or decides
it is a drum) and how its loudness changes over time, and turns every 60 Hz
tick into the AY register writes that make the same notes:

  * a tonal instrument becomes a tone at the note's pitch, its volume
    following the track's volume envelope and the sample's own decay;
  * an instrument with no clear pitch becomes noise;
  * when four voices sound at once, the quietest one waits for a free
    AY channel.

Stream format (inside the sound bank, see gamesound.py):
    priority u8, flags u8 (bit 0: loops), loop offset u16 (from the
    stream's start, valid when it loops), then one record per tick or run
    of ticks:
        n (1-14), then n pairs (register, value)  writes for this tick
        $80 + k (k = 1-127)                         k ticks with no writes
        $FF                                         end (or back to the loop)

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import math
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v2a_recipes  # noqa: E402

AY_CLOCK = 1789773
TICK_HZ = 60
MAX_TICKS = 20000
R_MIXER, R_NOISE = 7, 6
MIN_CYCLE = 8                   # shorter "cycles" are noise, not pitch
MAX_TONE_HZ = 2500              # a pitch above this is taken as noise
END, WAIT = 0xFF, 0x80


# ---- Following the Amiga player ------------------------------------------------

class NoteTrace:
    """A `mod` for v2a_recipes.Music that remembers what each channel plays."""

    def __init__(self):
        self.chans = {}             # cid -> dict(sample, rate, vol, start tick, loop)
        self.tick = 0

    def start(self, cid, data, size, rate, vol, loop_start=0, loop_end=0, pan=0, **kw):
        self.chans[cid] = dict(sample=bytes(data[:size]), rate=rate, vol=vol, born=self.tick,
                               loop=(loop_start, loop_end), inst=kw.get("inst"), period=kw.get("period"))

    def stop(self, cid):
        self.chans.pop(cid, None)

    def set_vol(self, cid, vol):
        if cid in self.chans:
            self.chans[cid]["vol"] = vol

    def set_freq(self, cid, rate):
        if cid in self.chans:
            self.chans[cid]["rate"] = rate


def loop_ticks(sound, resource):
    """Ticks before a looping track repeats: the longest channel's length."""
    longest = 0
    for p in sound.chan_init:
        if not p:
            continue
        q = p
        while v2a_recipes.be16(resource, q + 2) != 0xFFFF:
            q += 16
        longest = max(longest, v2a_recipes.be16(resource, q))
    return longest


def trace_track(sound, resource, ticks):
    """Per tick: {channel: (instrument key, rate, vol, age in ticks)} and the samples."""
    nt = NoteTrace()
    sound.start(nt, resource)
    states, samples = [], {}
    for t in range(ticks):
        nt.tick = t
        alive = sound.update() if t else True
        if not alive:
            break
        st = {}
        for cid, c in nt.chans.items():
            key = (c["inst"], c["sample"][:16], len(c["sample"]))
            samples[key] = (c["sample"], c["loop"])
            st[cid] = (key, c["rate"], c["vol"], t - c["born"])
        states.append(st)
    return states, samples


# ---- Instruments ---------------------------------------------------------------

class Instrument:
    """What a sample sounds like: its pitch in cycles per sample (or None for
    noise) and its loudness over playback position."""

    def __init__(self, sample, loop):
        x = np.frombuffer(sample, dtype=np.int8).astype(np.float64)
        self.x = x
        self.loop = loop if loop[1] - loop[0] > 2 else None      # 2-byte loops are silence
        probe = x
        if self.loop and len(x) < 512:
            # a short sample that loops a waveform: look at the waveform itself
            ls, le = self.loop
            probe = np.tile(x[ls:le], max(2, 2048 // (le - ls)))
        self.cycle, self.tonal = self.find_cycle(probe)
        # loudness of 64-sample windows (enough for a slow envelope)
        w = 64
        n = max(1, len(x) // w)
        self.rms = np.array([np.sqrt(np.mean(x[i * w:(i + 1) * w] ** 2)) for i in range(n)])
        self.window = w
        self.zero_cross = np.count_nonzero(np.diff(np.sign(x)) != 0) / max(1, len(x))

    @staticmethod
    def find_cycle(x):
        """Samples per waveform cycle, by autocorrelation; tonal if clear."""
        if len(x) < 16:
            return None, False
        seg = x[len(x) // 16:]
        seg = seg[:min(len(seg), 2048)]
        seg = seg - seg.mean()
        energy = np.dot(seg, seg)
        if energy <= 0:
            return None, False
        max_lag = min(len(seg) // 2, 1024)
        r = np.array([np.dot(seg[:-lag], seg[lag:]) / energy * len(seg) / (len(seg) - lag)
                      for lag in range(1, max_lag)])
        lags = np.arange(1, max_lag)
        peaks = [i for i in range(1, len(r) - 1) if r[i] > r[i - 1] and r[i] >= r[i + 1] and lags[i] >= MIN_CYCLE]
        if not peaks:
            return None, False
        best = max(r[i] for i in peaks)
        if best < 0.45:
            return None, False
        i = next(i for i in peaks if r[i] >= 0.85 * best)
        # parabolic refinement
        a, b, c = r[i - 1], r[i], r[i + 1]
        shift = 0.5 * (a - c) / (a - 2 * b + c) if (a - 2 * b + c) else 0.0
        return lags[i] + shift, True

    def loudness(self, pos):
        """Window loudness at sample position pos (following the loop)."""
        n = len(self.x)
        if pos >= n:
            if not self.loop:
                return 0.0
            ls, le = self.loop
            pos = ls + (pos - n) % max(1, le - ls) if le > ls else n - 1
        i = min(len(self.rms) - 1, int(pos) // self.window)
        return float(self.rms[i])


# ---- AY frames -------------------------------------------------------------------

def ay_level(amplitude):
    """Linear amplitude (1.0 = loudest) to an AY volume 0-15 (about 3 dB a step)."""
    if amplitude <= 0.0:
        return 0
    return max(0, min(15, int(round(15 + 2 * math.log2(amplitude)))))


def tone_period(freq):
    return max(1, min(4095, int(round(AY_CLOCK / (16.0 * freq)))))


def noise_period(inst, rate):
    """Noise pitch from how busy the sample is."""
    f = max(1.0, inst.zero_cross * rate / 2)
    return max(1, min(31, int(round(AY_CLOCK / (16.0 * f)))))


def frames(states, instruments):
    """AY register values per tick: list of 14-entry lists (None = don't care)."""
    peak = max((max(i.rms) for i in instruments.values() if len(i.rms)), default=1.0) or 1.0
    owner = [None, None, None]      # AY channel -> Paula channel
    out = []
    for st in states:
        voices = {}
        for cid, (key, rate, vol, age) in st.items():
            inst = instruments[key]
            pos = age * rate / TICK_HZ
            amp = min(1.0, vol / 64.0) * inst.loudness(pos) / peak
            voices[cid] = (ay_level(amp), inst, rate)
        # keep channels for voices still sounding, free the rest
        for ch in range(3):
            if owner[ch] is not None and (owner[ch] not in voices or voices[owner[ch]][0] == 0):
                owner[ch] = None
        for cid in sorted(voices, key=lambda c: -voices[c][0]):
            if cid in owner or voices[cid][0] == 0:
                continue
            if None in owner:
                owner[owner.index(None)] = cid
            else:
                quiet = min(range(3), key=lambda ch: voices[owner[ch]][0])
                if voices[owner[quiet]][0] < voices[cid][0]:
                    owner[quiet] = cid
        regs = [0] * 14
        mixer = 0x3F | 0xC0           # all tone and noise off; I/O ports as inputs
        noise = None
        for ch in range(3):
            cid = owner[ch]
            if cid is None:
                continue
            level, inst, rate = voices[cid]
            if inst.tonal and rate / inst.cycle <= MAX_TONE_HZ:
                tp = tone_period(rate / inst.cycle)
                regs[ch * 2] = tp & 0xFF
                regs[ch * 2 + 1] = tp >> 8
                mixer &= ~(1 << ch)
            else:
                noise = noise_period(inst, rate) if noise is None else noise
                mixer &= ~(8 << ch)
            regs[8 + ch] = level
        regs[R_NOISE] = noise if noise is not None else 0
        regs[R_MIXER] = mixer
        out.append(regs)
    return out


def busiest_tick(stream):
    """Most register writes in one tick of a stream."""
    pos, most = 4, 0
    while stream[pos] != END:
        b = stream[pos]
        pos += 1
        if not b & WAIT:
            most = max(most, b)
            pos += 2 * b
    return most


def encode(frame_list, priority, loop_at=None):
    """Register frames to the stream format; only changed registers are written."""
    body = bytearray()
    loop_offset = 0
    prev = [None] * 14
    wait = 0

    def flush():
        nonlocal wait
        while wait:
            k = min(127, wait)
            body.append(WAIT + k)
            wait -= k

    for t, regs in enumerate(frame_list):
        if loop_at is not None and t == loop_at:
            flush()
            loop_offset = len(body) + 4
            prev = [None] * 14          # the loop entry writes everything again
        writes = [(r, v) for r, v in enumerate(regs) if v != prev[r] and r not in (11, 12, 13)]
        # a register that does nothing this tick (tone of a silent channel) can stay
        writes = [(r, v) for r, v in writes if not (r < 6 and regs[8 + r // 2] == 0)]
        if writes:
            flush()
            body.append(len(writes))
            for r, v in writes:
                body += bytes([r, v])
                prev[r] = v
        else:
            wait += 1
    flush()
    body.append(END)
    flags = 1 if loop_at is not None else 0
    return bytes([priority, flags]) + struct.pack(">H", loop_offset) + bytes(body)


def convert_track(resource, ticks_limit=MAX_TICKS):
    """(stream bytes, frames, description) for one music resource."""
    name, sound = v2a_recipes.identify(resource)
    if name != "Music":
        raise ValueError("not a music track")
    length = loop_ticks(sound, resource)
    looped = sound.looped
    ticks = 2 * length + 2 if looped else ticks_limit
    states, samples = trace_track(sound, resource, ticks)
    instruments = {k: Instrument(s, lp) for k, (s, lp) in samples.items()}
    fr = frames(states, instruments)
    loop_at = None
    if looped:
        # the first full pass, then loop back to its start
        loop_at = 1
        fr = fr[:length + 1]
    stream = encode(fr, resource[4], loop_at)
    tonal = sum(1 for i in instruments.values() if i.tonal)
    busiest = busiest_tick(stream)
    desc = (f"music: {len(states) if not looped else length} ticks, {len(instruments)} instruments "
            f"({tonal} tonal), stream {len(stream)} bytes, at most {busiest} writes a tick"
            + (" looped" if looped else ""))
    return stream, fr, desc


# ---- Preview ---------------------------------------------------------------------

AY_LEVELS = [0.0] + [2 ** ((lv - 15) / 2.0) for lv in range(1, 16)]


def render(stream, seconds=30, rate=44100):
    """Play a stream through a simple AY-3-8913 model; returns float samples."""
    regs = [0] * 14
    regs[R_MIXER] = 0xFF
    pos = 4
    loop = struct.unpack_from(">H", stream, 2)[0] if stream[1] & 1 else None
    wait = 0
    out = []
    phase = [0.0, 0.0, 0.0]
    lfsr, nphase, nbit = 1, 0.0, 1
    per_tick = rate // TICK_HZ
    for _tick in range(int(seconds * TICK_HZ)):
        if wait:
            wait -= 1
        else:
            b = stream[pos]
            if b == END:
                if loop is None:
                    break
                pos = loop
                b = stream[pos]
            pos += 1
            if b & WAIT:
                wait = (b & 0x7F) - 1
            else:
                for _ in range(b):
                    regs[stream[pos]] = stream[pos + 1]
                    pos += 2
        buf = np.zeros(per_tick)
        n_hz = AY_CLOCK / 16.0 / max(1, regs[R_NOISE] & 0x1F)
        noise = np.empty(per_tick)
        for i in range(per_tick):
            nphase += n_hz / rate
            while nphase >= 1.0:
                nphase -= 1.0
                nbit = lfsr & 1
                lfsr = (lfsr >> 1) | (((lfsr ^ (lfsr >> 3)) & 1) << 16)
            noise[i] = nbit
        for ch in range(3):
            level = AY_LEVELS[regs[8 + ch] & 0x0F]
            if not level:
                continue
            tp = (regs[ch * 2] | (regs[ch * 2 + 1] & 0x0F) << 8) or 1
            f = AY_CLOCK / 16.0 / tp
            t = phase[ch] + np.arange(per_tick) * f / rate
            phase[ch] = (phase[ch] + per_tick * f / rate) % 1.0
            tone = (t % 1.0) < 0.5 if not regs[R_MIXER] & (1 << ch) else np.ones(per_tick, bool)
            nz = noise > 0 if not regs[R_MIXER] & (8 << ch) else np.ones(per_tick, bool)
            buf += np.where(tone & nz, level, 0.0)
        out.append(buf / 3.0)
    return np.concatenate(out) if out else np.zeros(1)
