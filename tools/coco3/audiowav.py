#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Offline WAV renderers for SPUTM-CoCo's logged sound chip writes.

Renders register/byte streams captured by fastsim or coco3sim to 16-bit mono
PCM WAV files without external audio libraries or MAME ROMs:

  - SN76489 (Games Master Cartridge, $FF41)
  - AY-3-8913 (Tandy Speech/Sound Cartridge, $FF7E)
  - YM2413 / OPLL (SuperSprite FM+, $FF76/$FF77)
  - YM3812 / OPL2 (Multi-Pak AdLib, $FF50/$FF51)
"""

import math
import struct
import wave

TWO_PI = 2.0 * math.pi


def _write_wav(path, samples, sample_rate=22050):
    with wave.open(path, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sample_rate)
        clamped = (max(-32767, min(32767, int(s))) for s in samples)
        wf.writeframes(struct.pack(f"<{len(samples)}h", *clamped))


def _group_by_frame(events, fps=60.0):
    """Return (max_frame, dict[frame -> list[event]]) from (frame, ...) tuples."""
    if not events:
        return 0, {}
    by_frame = {}
    max_f = 0
    for ev in events:
        f = int(ev[0])
        if f > max_f:
            max_f = f
        by_frame.setdefault(f, []).append(ev[1:])
    return max_f, by_frame


# ---- SN76489 (Games Master Cartridge) --------------------------------------

_SN_VOL = [0.0 if i == 15 else 10.0 ** (-2.0 * i / 20.0) for i in range(16)]


def render_gmc(events, out_wav, sample_rate=22050, fps=60.0, clock=3579545.0):
    """Render [(frame, byte), ...] written to $FF41 to a 16-bit mono WAV."""
    max_f, by_frame = _group_by_frame(events, fps)
    total_frames = max_f + 1
    spf = sample_rate / fps

    period = [0, 0, 0, 0]
    vol = [15, 15, 15, 15]
    phase = [0.0, 0.0, 0.0, 0.0]
    latched_ch = 0
    latched_vol = False
    lfsr = 0x4000
    noise_out = 1.0

    samples = []
    next_f = 0
    total_samples = int(total_frames * spf)
    for n in range(total_samples):
        cur_f = int(n / spf)
        while next_f <= cur_f:
            for (b,) in by_frame.get(next_f, ()):
                if b & 0x80:
                    latched_ch = (b >> 5) & 3
                    latched_vol = bool(b & 0x10)
                    if latched_vol:
                        vol[latched_ch] = b & 15
                    else:
                        period[latched_ch] = (period[latched_ch] & 0x3F0) | (b & 15)
                else:
                    if latched_vol:
                        vol[latched_ch] = b & 15
                    elif latched_ch == 3:
                        period[3] = b & 7
                    else:
                        period[latched_ch] = (period[latched_ch] & 0x00F) | ((b & 0x3F) << 4)
            next_f += 1

        acc = 0.0
        for ch in range(3):
            p = period[ch]
            if p > 0 and vol[ch] < 15:
                freq = clock / (32.0 * p)
                phase[ch] = (phase[ch] + freq / sample_rate) % 1.0
                acc += (1.0 if phase[ch] < 0.5 else -1.0) * _SN_VOL[vol[ch]]

        if vol[3] < 15:
            rate_bits = period[3] & 3
            if rate_bits == 3:
                np = period[2] or 1
                nfreq = clock / (32.0 * np)
            else:
                nfreq = clock / (512.0 * (1 << rate_bits))
            phase[3] += nfreq / sample_rate
            while phase[3] >= 1.0:
                phase[3] -= 1.0
                white = bool(period[3] & 4)
                fb = ((lfsr ^ (lfsr >> 3)) & 1) if white else (lfsr & 1)
                lfsr = (lfsr >> 1) | (fb << 14)
                noise_out = 1.0 if (lfsr & 1) else -1.0
            acc += noise_out * _SN_VOL[vol[3]]

        samples.append(acc * 6000.0)

    _write_wav(out_wav, samples, sample_rate)
    return len(samples)


# ---- AY-3-8913 (Speech/Sound Cartridge) ------------------------------------

_AY_VOL = [0.0 if i == 0 else (2.0 ** ((i - 15) / 2.0)) for i in range(16)]


def render_ssc(events, out_wav, sample_rate=22050, fps=60.0, clock=1789773.0):
    """Render [(frame, byte), ...] written to $FF7E (reg, val pairs) to WAV."""
    max_f, by_frame = _group_by_frame(events, fps)
    total_frames = max_f + 1
    spf = sample_rate / fps

    regs = [0] * 16
    regs[7] = 0x3F
    expect_reg = True
    cur_reg = 0
    phase = [0.0, 0.0, 0.0]
    noise_phase = 0.0
    lfsr = 0x1FFFF
    noise_out = 1.0

    samples = []
    next_f = 0
    total_samples = int(total_frames * spf)
    for n in range(total_samples):
        cur_f = int(n / spf)
        while next_f <= cur_f:
            for (b,) in by_frame.get(next_f, ()):
                if expect_reg:
                    cur_reg = b & 15
                    expect_reg = False
                else:
                    regs[cur_reg] = b
                    expect_reg = True
            next_f += 1

        np = max(1, regs[6] & 0x1F)
        nfreq = clock / (16.0 * np)
        noise_phase += nfreq / sample_rate
        while noise_phase >= 1.0:
            noise_phase -= 1.0
            fb = (lfsr ^ (lfsr >> 3)) & 1
            lfsr = (lfsr >> 1) | (fb << 16)
            noise_out = 1.0 if (lfsr & 1) else -1.0

        acc = 0.0
        mixer = regs[7]
        for ch in range(3):
            tp = regs[ch * 2] | ((regs[ch * 2 + 1] & 0x0F) << 8)
            tone_on = not (mixer & (1 << ch))
            noise_on = not (mixer & (8 << ch))
            amp = _AY_VOL[regs[8 + ch] & 15]
            if amp <= 0.0 or (not tone_on and not noise_on):
                continue
            t_out = 1.0
            if tone_on and tp > 0:
                freq = clock / (16.0 * tp)
                phase[ch] = (phase[ch] + freq / sample_rate) % 1.0
                t_out = 1.0 if phase[ch] < 0.5 else -1.0
            out = t_out if not noise_on else (noise_out if not tone_on else 0.5 * (t_out + noise_out))
            acc += out * amp

        samples.append(acc * 6000.0)

    _write_wav(out_wav, samples, sample_rate)
    return len(samples)


# ---- YM2413 / OPLL (SuperSprite FM+) ---------------------------------------

# Approximate modulator/carrier ratios & total level for YM2413 ROM instruments 1..15
_OPLL_PATCHES = [
    (1, 1, 0, 0),    # 0: user (overridden by regs 0..7)
    (1, 1, 24, 3),   # 1: Violin
    (3, 1, 20, 4),   # 2: Guitar
    (1, 1, 18, 2),   # 3: Piano
    (1, 1, 32, 0),   # 4: Flute
    (2, 1, 22, 2),   # 5: Clarinet
    (1, 1, 16, 4),   # 6: Oboe
    (1, 1, 14, 5),   # 7: Trumpet
    (2, 1, 28, 1),   # 8: Organ
    (1, 1, 20, 3),   # 9: Horn
    (1, 1, 26, 2),   # 10: Synth
    (4, 1, 18, 4),   # 11: Harpsichord
    (1, 1, 30, 1),   # 12: Vibraphone
    (1, 1, 22, 2),   # 13: Synth Bass
    (1, 1, 24, 1),   # 14: Acoustic Bass
    (2, 1, 20, 2),   # 15: Electric Guitar
]


def render_ym2413(events, out_wav, sample_rate=22050, fps=60.0, clock=3579545.0):
    """Render [(frame, reg, val), ...] written to YM2413 ($FF76/$FF77) to WAV."""
    max_f, by_frame = _group_by_frame(events, fps)
    total_frames = max_f + 1
    spf = sample_rate / fps

    regs = [0] * 64
    c_phase = [0.0] * 9
    m_phase = [0.0] * 9
    env = [0.0] * 9
    prev_key = [False] * 9
    noise_lfsr = 0x4001

    samples = []
    next_f = 0
    total_samples = int(total_frames * spf)
    base_hz = clock / 72.0 / (1 << 18)

    for n in range(total_samples):
        cur_f = int(n / spf)
        while next_f <= cur_f:
            for r, v in by_frame.get(next_f, ()):
                if r < 64:
                    regs[r] = v
            next_f += 1

        rhythm = bool(regs[0x0E] & 0x20)
        melody_ch = 6 if rhythm else 9
        acc = 0.0

        for ch in range(melody_ch):
            fnum = regs[0x10 + ch] | ((regs[0x20 + ch] & 1) << 8)
            block = (regs[0x20 + ch] >> 1) & 7
            key_on = bool(regs[0x20 + ch] & 0x10)
            if key_on and not prev_key[ch]:
                env[ch] = 1.0
            prev_key[ch] = key_on
            if key_on:
                env[ch] = max(0.25, env[ch] * 0.9997)
            else:
                env[ch] *= 0.9985
            if env[ch] < 0.005 or fnum == 0:
                continue

            vol_idx = regs[0x30 + ch] & 0x0F
            inst = (regs[0x30 + ch] >> 4) & 0x0F
            if inst == 0:
                mmul = max(1, regs[0] & 0x0F)
                cmul = max(1, regs[1] & 0x0F)
                tl = regs[2] & 0x3F
                mod_idx = max(0.2, (63 - tl) / 16.0)
            else:
                mmul, cmul, tl, fb = _OPLL_PATCHES[inst]
                mod_idx = max(0.2, (63 - tl) / 18.0)

            freq = fnum * (1 << block) * base_hz
            amp = (10.0 ** (-3.0 * vol_idx / 20.0)) * env[ch]
            m_phase[ch] = (m_phase[ch] + (freq * mmul) / sample_rate) % 1.0
            c_phase[ch] = (c_phase[ch] + (freq * cmul) / sample_rate) % 1.0
            mod = math.sin(TWO_PI * m_phase[ch]) * mod_idx
            acc += math.sin(TWO_PI * c_phase[ch] + mod) * amp

        if rhythm and (regs[0x0E] & 0x1F):
            noise_lfsr = (noise_lfsr >> 1) | (((noise_lfsr ^ (noise_lfsr >> 2)) & 1) << 14)
            nz = 1.0 if (noise_lfsr & 1) else -1.0
            if regs[0x0E] & 0x10:  # BD
                acc += math.sin(TWO_PI * (n * 80.0 / sample_rate)) * 0.6
            if regs[0x0E] & 0x0F:  # SD/TOM/TC/HH
                acc += nz * 0.35

        samples.append(acc * 4500.0)

    _write_wav(out_wav, samples, sample_rate)
    return len(samples)


# ---- YM3812 / OPL2 ($FF50/$FF51) -------------------------------------------

_OPL_SLOT_MAP = [
    (0, 3), (1, 4), (2, 5),
    (8, 11), (9, 12), (10, 13),
    (16, 19), (17, 20), (18, 21),
]
_OPL_MUL = [0.5, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10, 12, 12, 15, 15]


def _opl_wave(phase, ws):
    s = math.sin(TWO_PI * phase)
    if ws == 1:
        return s if phase < 0.5 else 0.0
    if ws == 2:
        return abs(s)
    if ws == 3:
        return s if (phase < 0.25 or (0.5 <= phase < 0.75)) else 0.0
    return s


def render_opl2(events, out_wav, sample_rate=22050, fps=60.0, clock=3579545.0):
    """Render [(frame, reg, val), ...] written to OPL2 ($FF50/$FF51) to WAV."""
    max_f, by_frame = _group_by_frame(events, fps)
    total_frames = max_f + 1
    spf = sample_rate / fps

    regs = [0] * 256
    c_phase = [0.0] * 9
    m_phase = [0.0] * 9
    env = [0.0] * 9
    prev_key = [False] * 9

    samples = []
    next_f = 0
    total_samples = int(total_frames * spf)
    base_hz = clock / 72.0 / (1 << 19)

    for n in range(total_samples):
        cur_f = int(n / spf)
        while next_f <= cur_f:
            for r, v in by_frame.get(next_f, ()):
                regs[r & 0xFF] = v
            next_f += 1

        acc = 0.0
        for ch, (mslot, cslot) in enumerate(_OPL_SLOT_MAP):
            fnum = regs[0xA0 + ch] | ((regs[0xB0 + ch] & 3) << 8)
            block = (regs[0xB0 + ch] >> 2) & 7
            key_on = bool(regs[0xB0 + ch] & 0x20)
            if key_on and not prev_key[ch]:
                env[ch] = 1.0
            prev_key[ch] = key_on
            if key_on:
                env[ch] = max(0.25, env[ch] * 0.9997)
            else:
                env[ch] *= 0.9985
            if env[ch] < 0.005 or fnum == 0:
                continue

            freq = fnum * (1 << block) * base_hz
            mmul = _OPL_MUL[regs[0x20 + mslot] & 15]
            cmul = _OPL_MUL[regs[0x20 + cslot] & 15]
            mtl = regs[0x40 + mslot] & 0x3F
            ctl = regs[0x40 + cslot] & 0x3F
            mws = regs[0xE0 + mslot] & 3
            cws = regs[0xE0 + cslot] & 3
            additive = bool(regs[0xC0 + ch] & 1)

            mamp = (10.0 ** (-0.75 * mtl / 20.0)) * env[ch]
            camp = (10.0 ** (-0.75 * ctl / 20.0)) * env[ch]
            m_phase[ch] = (m_phase[ch] + (freq * mmul) / sample_rate) % 1.0
            c_phase[ch] = (c_phase[ch] + (freq * cmul) / sample_rate) % 1.0
            mod = _opl_wave(m_phase[ch], mws) * mamp * 2.5
            if additive:
                acc += (_opl_wave(c_phase[ch], cws) * camp + mod * 0.4)
            else:
                acc += _opl_wave((c_phase[ch] + mod / TWO_PI) % 1.0, cws) * camp

        samples.append(acc * 4500.0)

    _write_wav(out_wav, samples, sample_rate)
    return len(samples)
