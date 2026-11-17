"""A small model of the Amiga's four sound channels, for offline rendering.

Implements the `mod` interface that v2a_recipes.py sounds drive, and mixes
the channels down to one mono stream at any output rate. Each output
sample is the average of the source samples it covers (a box filter), as
ScummVM's mixer does, which keeps the high Amiga rates from aliasing when
rendered at a few kHz.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import numpy as np

TICK_HZ = 60


class Channel:
    def __init__(self, data, rate, vol, loop_start, loop_end):
        src = np.frombuffer(bytes(data), dtype=np.int8).astype(np.float64)
        self.src = src
        self.cum = np.concatenate(([0.0], np.cumsum(src)))     # cum[i] = sum of src[:i]
        self.rate = rate
        self.vol = vol
        self.looped = loop_start != loop_end
        self.ls = min(loop_start, len(src))
        self.le = min(loop_end, len(src)) if self.looped else len(src)
        if self.looped and self.le <= self.ls:
            self.looped = False
            self.le = len(src)
        self.pos = 0.0          # frames played so far (unrolled)
        self.key = (bytes(data), loop_start, loop_end)
        self.fresh = True
        self.age = 0            # ticks since it started

    def integral(self, x):
        """Sum of the played sample stream over [0, x) frames (x a numpy array)."""
        cum, src = self.cum, self.src
        out = np.empty_like(x)
        head = x <= self.le
        xi = x[head]
        i = np.minimum(np.floor(xi).astype(np.int64), len(src) - 1)
        out[head] = cum[i] + (xi - i) * src[i]
        if self.looped and not head.all():
            loop_len = self.le - self.ls
            loop_sum = cum[self.le] - cum[self.ls]
            r = x[~head] - self.le
            k = np.floor(r / loop_len)
            rem = r - k * loop_len
            j = self.ls + rem
            ji = np.minimum(np.floor(j).astype(np.int64), len(src) - 1)
            part = cum[ji] + (j - ji) * src[ji] - cum[self.ls]
            out[~head] = cum[self.le] + k * loop_sum + part
        return out

    def render(self, n, out_rate):
        """Mix n output samples; returns (samples, still_playing)."""
        step = self.rate / out_rate
        edges = self.pos + step * np.arange(n + 1)
        playing = True
        if not self.looped:
            end = len(self.src)
            if edges[-1] > end:
                playing = False
                edges = np.minimum(edges, end)
        f = self.integral(edges)
        vals = (f[1:] - f[:-1]) / step
        self.pos = edges[-1]
        return vals * self.vol / 256.0, playing


class Mixer:
    """The `mod` object for v2a_recipes sounds."""

    def __init__(self, out_rate):
        self.out_rate = out_rate
        self.chans = {}
        self.events = []        # (tick, kind, chan, args) for the AY converter

    def start(self, cid, data, size, rate, vol, loop_start=0, loop_end=0, pan=0, **kw):
        c = Channel(data[:size], rate, vol, loop_start, loop_end)
        c.data, c.loop_start, c.loop_end, c.info = bytes(data[:size]), loop_start, loop_end, kw
        self.chans[cid] = c

    def stop(self, cid):
        self.chans.pop(cid, None)

    def set_vol(self, cid, vol):
        if cid in self.chans:
            self.chans[cid].vol = vol

    def set_freq(self, cid, rate):
        if cid in self.chans:
            self.chans[cid].rate = rate

    def signature(self):
        """What the channels are doing this tick, for spotting repeats."""
        sig = []
        for cid in sorted(self.chans):
            c = self.chans[cid]
            sig.append((cid, c.key, c.rate, c.vol, c.fresh, None if c.looped else c.age))
        return tuple(sig)

    def render_tick(self, n):
        mix = np.zeros(n)
        for cid in list(self.chans):
            c = self.chans[cid]
            c.fresh = False
            c.age += 1
            vals, playing = c.render(n, self.out_rate)
            mix[:len(vals)] += vals
            if not playing:
                del self.chans[cid]
        return mix


class Trace:
    """Everything one sound did, tick by tick."""

    def __init__(self):
        self.samples = None     # mono float array, all ticks
        self.tick_start = []    # first sample of each tick
        self.states = []        # per tick: {chan: (key, data, rate, vol, loop_start, loop_end, fresh)}
        self.sigs = []
        self.ended = False      # the sound stopped by itself
        self.repeat = None      # (first tick, period) when it settles into a repeat


def trace(sound, resource, out_rate, max_ticks=3600):
    """Play a v2a_recipes sound for up to max_ticks, recording what it does.

    As in ScummVM, the sound starts, then each tick it is updated and the
    channels are mixed; when update() returns False its channels stop.
    One Paula channel at full volume spans about +-127 in the samples.
    """
    mix = Mixer(out_rate)
    sound.start(mix, resource)
    tr = Trace()
    chunks = []
    acc = 0.0
    total = 0
    for _tick in range(max_ticks):
        if not sound.update():
            tr.ended = True
            break
        tr.sigs.append(mix.signature())
        tr.states.append({cid: (c.key, c.data, c.rate, c.vol, c.loop_start, c.loop_end, c.fresh)
                          for cid, c in mix.chans.items()})
        acc += out_rate / TICK_HZ
        n = int(acc)
        acc -= n
        tr.tick_start.append(total)
        chunks.append(mix.render_tick(n))
        total += n
    tr.tick_start.append(total)
    tr.samples = np.concatenate(chunks) if chunks else np.zeros(0)
    if not tr.ended:
        tr.repeat = _find_repeat(tr.sigs)
    return tr


def _find_repeat(sigs, max_period=900):
    """Smallest (start tick, period) such that the channel state repeats from start on."""
    n = len(sigs)
    tail = n // 2
    for p in range(1, max_period + 1):
        if n - p <= tail:
            break
        if all(sigs[t] == sigs[t + p] for t in range(tail, n - p)):
            t0 = tail
            while t0 > 0 and sigs[t0 - 1] == sigs[t0 - 1 + p]:
                t0 -= 1
            return t0, p
    return None
