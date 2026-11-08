#!/usr/bin/env python3
"""SPUTM-CoCo music converter: Amiga music tracks to YM2413 (OPLL) streams for
the SuperSprite FM+ cartridge.

The SuperSprite FM+ (DragonPlus Electronics) has a YM2413 FM synthesizer
clocked at 3.579545 MHz, at $FF76 (register number) and $FF77 (value) in
its native jumper setting. The YM2413 has nine melodic channels with 15
built-in instruments, or six melodic channels plus a five-piece drum kit
in rhythm mode, which is how the tracks are played here:

  * each Amiga voice (four at most) gets its own melodic channel, 0-3, so
    nothing has to share;
  * each Amiga instrument is given the built-in instrument that best fits
    its sample: bass for low notes, sustained sounds (organ, flute,
    strings) for samples that loop, struck ones (piano, guitar,
    vibraphone) for samples that die away, brighter choices for brighter
    samples;
  * an instrument with no clear pitch becomes a drum: bass drum, snare or
    hi-hat by how bright it is;
  * a note starts with key off then key on, so repeated notes restrike;
    the channel volume follows the track's own volume envelope.

The stream format is aymusic.py's (register/value pairs per tick, waits,
end), with YM2413 register numbers.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aymusic  # noqa: E402
import v2a_recipes  # noqa: E402

OPLL_CLOCK = 3579545
SAMPLE_HZ = OPLL_CLOCK / 72.0

# built-in instruments
VIOLIN, GUITAR, PIANO, FLUTE, CLARINET, OBOE, TRUMPET, ORGAN, HORN, SYNTH, \
    HARPSICHORD, VIBRAPHONE, SYNTH_BASS, ACOUSTIC_BASS, ELECTRIC_GUITAR = range(1, 16)

# rhythm mode: $0E key bits and volume registers
R_RHYTHM = 0x0E
RHYTHM_ON = 0x20
BD, SD, TOM, CYM, HH = 0x10, 0x08, 0x04, 0x02, 0x01
RHYTHM_FNUM = {0x16: 0x20, 0x17: 0x50, 0x18: 0xC0, 0x26: 0x05, 0x27: 0x05, 0x28: 0x01}
MELODIC = 4                     # channels 0-3 carry the Amiga voices


def fnum_block(freq):
    """(F-number, block) for a frequency in Hz."""
    for block in range(8):
        f = int(round(freq * (1 << (19 - block)) / SAMPLE_HZ))
        if f < 512:
            return max(1, f), block
    return 511, 7


def attenuation(amplitude):
    """Linear amplitude (1.0 loudest) to YM2413 attenuation 0-15 (3 dB steps)."""
    if amplitude <= 0:
        return 15
    return max(0, min(15, int(round(-2 * math.log2(amplitude)))))


class Voice:
    """How one Amiga instrument is played on the YM2413."""

    def __init__(self, inst, rates):
        self.inst = inst
        rate = sorted(rates)[len(rates) // 2] if rates else 8000
        self.drum = None
        self.preset = None
        pitch = rate / inst.cycle if inst.tonal else None
        if pitch is None or pitch > aymusic.MAX_TONE_HZ:
            bright = inst.zero_cross * rate / 2
            self.drum = BD if bright < 300 else SD if bright < 2500 else HH
            return
        x = inst.rms
        decays = len(x) > 4 and x[-1] < 0.35 * max(x) and not inst.loop
        harmonics = inst.zero_cross * inst.cycle / 2      # crossings per cycle, about the main harmonic
        if pitch < 60 and decays:
            self.drum = BD
        elif pitch < 140:
            self.preset = ACOUSTIC_BASS if decays else SYNTH_BASS
        elif decays:
            self.preset = VIBRAPHONE if harmonics < 1.5 else PIANO if harmonics < 3 else HARPSICHORD
        else:
            self.preset = FLUTE if harmonics < 1.5 else ORGAN if harmonics < 3 else VIOLIN

    def describe(self):
        if self.drum:
            return {BD: "bass drum", SD: "snare", HH: "hi-hat"}[self.drum]
        names = ["", "violin", "guitar", "piano", "flute", "clarinet", "oboe", "trumpet", "organ",
                 "horn", "synth", "harpsichord", "vibraphone", "synth bass", "acoustic bass", "electric guitar"]
        return names[self.preset]


def writes_per_tick(states, voices, loudness_peak, full_at=None):
    """YM2413 register writes for each tick (lists of (register, value)).
    At tick full_at (a loop's entry) every register is written, keys off
    first, so the loop starts from the same state each time round."""
    out = []
    regs = {}                       # last value written
    keyed = [None] * MELODIC        # instrument key keyed on each channel
    first = True
    for st in states:
        w = []

        def put(r, v, force=False):
            if force or regs.get(r) != v:
                w.append((r, v))
                regs[r] = v

        if first:
            put(R_RHYTHM, RHYTHM_ON, True)
            for r, v in RHYTHM_FNUM.items():
                put(r, v, True)
            first = False
        drums = 0
        drum_vol = {BD: 15, SD: 15, HH: 15}
        for ch in range(MELODIC):
            v = st.get(ch)
            if v is None:
                if keyed[ch] is not None:
                    put(0x20 + ch, regs.get(0x20 + ch, 0) & 0x0F)     # key off
                    keyed[ch] = None
                continue
            key, rate, vol, age = v
            voice = voices[key]
            inst = voice.inst
            amp = min(1.0, vol / 64.0) * max(inst.rms) / loudness_peak
            pos = age * rate / aymusic.TICK_HZ
            if inst.loudness(pos) == 0:
                amp = 0.0                                             # sample over
            if voice.drum:
                if age == 0 and amp > 0:
                    drums |= voice.drum
                    drum_vol[voice.drum] = min(drum_vol[voice.drum], attenuation(amp))
                continue
            if amp == 0:
                if keyed[ch] is not None:
                    put(0x20 + ch, regs.get(0x20 + ch, 0) & 0x0F)
                    keyed[ch] = None
                continue
            f, block = fnum_block(rate / inst.cycle)
            att = attenuation(amp)
            put(0x30 + ch, (voice.preset << 4) | att)
            if age == 0 or keyed[ch] != key:
                if keyed[ch] is not None:
                    put(0x20 + ch, regs.get(0x20 + ch, 0) & 0x0F, True)   # key off: restrike
                put(0x10 + ch, f & 0xFF, True)
                put(0x20 + ch, 0x10 | (block << 1) | (f >> 8), True)       # key on
                keyed[ch] = key
            else:
                put(0x10 + ch, f & 0xFF)
                put(0x20 + ch, 0x10 | (block << 1) | (f >> 8))
        if drums:
            put(0x36, drum_vol[BD])
            put(0x37, (drum_vol[HH] << 4) | drum_vol[SD])
            put(R_RHYTHM, RHYTHM_ON, True)                     # drum keys off
            put(R_RHYTHM, RHYTHM_ON | drums, True)             # and on: strike
        if full_at is not None and len(out) == full_at:
            w = [(0x20 + ch, 0) for ch in range(MELODIC)] + \
                [(r, regs[r]) for r in sorted(regs) if r != R_RHYTHM] + [(R_RHYTHM, regs[R_RHYTHM])]
        out.append(w)
    return out


def silence():
    """Writes that stop everything (used by the player when music stops)."""
    return [(R_RHYTHM, 0)] + [(0x20 + ch, 0) for ch in range(9)]


def encode(tick_writes, priority, loop_at=None):
    body = bytearray()
    loop_offset = 0
    wait = 0

    def flush():
        nonlocal wait
        while wait:
            k = min(127, wait)
            body.append(aymusic.WAIT + k)
            wait -= k

    for t, w in enumerate(tick_writes):
        if loop_at is not None and t == loop_at:
            flush()
            loop_offset = len(body) + 4
        if w:
            flush()
            assert len(w) < aymusic.WAIT
            body.append(len(w))
            for r, v in w:
                body += bytes([r, v])
        else:
            wait += 1
    flush()
    body.append(aymusic.END)
    flags = 1 if loop_at is not None else 0
    return bytes([priority, flags]) + struct.pack(">H", loop_offset) + bytes(body)


def convert_track(resource):
    """(stream bytes, description) for one music resource."""
    name, sound = v2a_recipes.identify(resource)
    if name != "Music":
        raise ValueError("not a music track")
    length = aymusic.loop_ticks(sound, resource)
    looped = sound.looped
    ticks = 2 * length + 2 if looped else aymusic.MAX_TICKS
    states, samples = aymusic.trace_track(sound, resource, ticks)
    instruments = {k: aymusic.Instrument(s, lp) for k, (s, lp) in samples.items()}
    rates = {}
    for st in states:
        for _cid, (key, rate, _v, _a) in st.items():
            rates.setdefault(key, []).append(rate)
    voices = {k: Voice(i, rates.get(k, [])) for k, i in instruments.items()}
    peak = max((max(i.rms) for i in instruments.values() if len(i.rms)), default=1.0) or 1.0
    loop_at = 1 if looped else None
    tw = writes_per_tick(states, voices, peak, full_at=loop_at)
    if looped:
        tw = tw[:length + 1]
    stream = encode(tw, resource[4], loop_at)
    kinds = ", ".join(sorted({v.describe() for v in voices.values()}))
    desc = f"FM stream {len(stream)} bytes, at most {aymusic.busiest_tick(stream)} writes a tick ({kinds})"
    return stream, desc
