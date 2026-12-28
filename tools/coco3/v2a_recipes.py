# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""How each Amiga SCUMM v2 sound (Zak McKracken, Maniac Mansion) is played.

The Amiga sound resources carry their own 68000 player code. ScummVM's
Amiga v2 sound player (engines/scumm/players/player_v2a.cpp) identifies
each one by the CRC-32 of that code and replays it with a hand-written
equivalent. This module is a Python port of those equivalents, so the
CoCo tools can turn the music into AY-3-8913 or YM2413 notes.

Ported from ScummVM, (C) the ScummVM team, GPL version 3 or later.

Each sound drives a `mod` object with the same calls as ScummVM's
Player_MOD (four Paula channels):

    start(chan_id, data, size, rate, vol, loop_start=0, loop_end=0, pan=0)
    stop(chan_id)
    set_vol(chan_id, vol)        vol 0-255
    set_freq(chan_id, rate)      sample rate in Hz

`data` is a bytes object of signed 8-bit samples. A channel loops
[loop_start, loop_end) after playing up to loop_end, when the two differ.
Sounds are updated 60 times a second; update() returns False once the
sound has finished.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import struct
import zlib

BASE = 3579545          # NTSC Paula clock, as ScummVM uses


def rate(period):
    return BASE // period


def be16(data, off):
    return struct.unpack_from(">H", data, off)[0]


class Sound:
    """Base: remembers the resource and the channels it uses."""
    nchan = 1

    def begin(self, mod, data):
        self.mod = mod
        self.data = data

    def stop(self):
        for i in range(4):
            self.mod.stop(i)


class Single(Sound):
    def __init__(self, offset, size, freq, vol):
        self.o, self.s, self.f, self.v = offset, size, freq, vol

    def start(self, mod, data):
        self.begin(mod, data)
        mod.start(0, data[self.o:self.o + self.s], self.s, rate(self.f), (self.v << 2) | (self.v >> 4))
        self.ticks = 1 + (60 * self.s * self.f) // BASE

    def update(self):
        self.ticks -= 1
        return self.ticks != 0


class SingleLooped(Sound):
    def __init__(self, offset, size, freq, vol, loopoffset=0, loopsize=None):
        self.o, self.s, self.f, self.v = offset, size, freq, vol
        self.lo = loopoffset
        self.ls = size if loopsize is None else loopsize

    def start(self, mod, data):
        self.begin(mod, data)
        mod.start(0, data[self.o:self.o + self.s], self.s, rate(self.f), (self.v << 2) | (self.v >> 4),
                  self.lo, self.lo + self.ls)

    def update(self):
        return True


class MultiLooped(Sound):
    def __init__(self, offset, size, f1, v1, f2, v2):
        self.o, self.s, self.f1, self.v1, self.f2, self.v2 = offset, size, f1, v1, f2, v2

    def start(self, mod, data):
        self.begin(mod, data)
        d = data[self.o:self.o + self.s]
        mod.start(0, d, self.s, rate(self.f1), (self.v1 << 1) | (self.v1 >> 5), 0, self.s, -127)
        mod.start(1, d, self.s, rate(self.f2), (self.v2 << 1) | (self.v2 >> 5), 0, self.s, 127)

    def update(self):
        return True


class MultiLoopedDuration(MultiLooped):
    def __init__(self, offset, size, f1, v1, f2, v2, frames):
        super().__init__(offset, size, f1, v1, f2, v2)
        self.dur = frames

    def start(self, mod, data):
        super().start(mod, data)
        self.ticks = 0

    def update(self):
        self.ticks += 1
        return self.ticks < self.dur


class SingleLoopedPitchbend(Sound):
    def __init__(self, offset, size, f1, f2, vol, step):
        self.o, self.s, self.f1, self.f2, self.v, self.step = offset, size, f1, f2, vol, step

    def start(self, mod, data):
        self.begin(mod, data)
        self.cur = self.f1
        mod.start(0, data[self.o:self.o + self.s], self.s, rate(self.cur), (self.v << 2) | (self.v >> 4), 0, self.s)

    def update(self):
        if self.f1 < self.f2:
            self.cur += self.step
            if self.cur > self.f2:
                self.cur = self.f2
            else:
                self.mod.set_freq(0, rate(self.cur))
        else:
            self.cur -= self.step
            if self.cur < self.f2:
                self.cur = self.f2
            else:
                self.mod.set_freq(0, rate(self.cur))
        return True


class Special_Maniac69(Sound):
    def __init__(self, offset, size, freq, vol):
        self.o, self.s, self.f, self.v = offset, size, freq, vol

    def start(self, mod, data):
        self.begin(mod, data)
        self.vol = (self.v << 3) | (self.v >> 3)
        self.cur = self.f
        mod.start(0, data[self.o:self.o + self.s], self.s, rate(self.cur), self.vol >> 1, 0, self.s)

    def update(self):
        self.cur += 2
        self.mod.set_freq(0, rate(self.cur))
        self.vol -= 1
        if self.vol == 0:
            return False
        self.mod.set_vol(0, self.vol >> 1)
        return True


class Special_ManiacDing(Sound):
    def __init__(self, offset, size, freq, fade1, fade2):
        self.o, self.s, self.f, self.fade1, self.fade2 = offset, size, freq, fade1, fade2

    def start(self, mod, data):
        self.begin(mod, data)
        self.vol, self.dir = 1, 0
        mod.start(0, data[self.o:self.o + self.s], self.s, rate(self.f), self.vol, 0, self.s)

    def update(self):
        if self.dir == 0:
            self.vol += self.fade1
            if self.vol > 0x3F:
                self.vol, self.dir = 0x3F, 1
        else:
            self.vol -= self.fade2
            if self.vol < 1:
                return False
        self.mod.set_vol(0, (self.vol << 2) | (self.vol >> 4))
        return True


class Special_ZakStereoDing(Sound):
    def __init__(self, offset, size, f1, f2, fade1, fade2):
        self.o, self.s, self.f1, self.f2, self.fade1, self.fade2 = offset, size, f1, f2, fade1, fade2

    def start(self, mod, data):
        self.begin(mod, data)
        self.vol, self.dir = 1, 0
        d = data[self.o:self.o + self.s]
        mod.start(0, d, self.s, rate(self.f1), 1, 0, self.s, -127)
        mod.start(1, d, self.s, rate(self.f2), 1, 0, self.s, 127)

    def update(self):
        if self.dir == 0:
            self.vol += self.fade1
            if self.vol > 0x3F:
                self.vol, self.dir = 0x3F, 1
        else:
            self.vol -= self.fade2
            if self.vol < 1:
                return False
        v = (self.vol << 1) | (self.vol >> 5)
        self.mod.set_vol(0, v)
        self.mod.set_vol(1, v)
        return True


class Special_ManiacTentacle(Sound):
    def __init__(self, offset, size, f1, f2, step):
        self.o, self.s, self.f1, self.f2, self.step = offset, size, f1, f2, step

    def start(self, mod, data):
        self.begin(mod, data)
        self.cur, self.vol = self.f1, 0x3F
        mod.start(0, data[self.o:self.o + self.s], self.s, rate(self.cur), (self.vol << 2) | (self.vol >> 4), 0, self.s)

    def update(self):
        if self.cur > self.f2:
            self.vol = 0x3F + self.f2 - self.cur
        if self.vol < 1:
            return False
        self.cur += self.step
        self.mod.set_freq(0, rate(self.cur))
        self.mod.set_vol(0, ((self.vol << 2) | (self.vol >> 4)) & 0xFF)
        return True


class Special_Maniac59(Sound):
    def __init__(self, offset, size, f1, f2, step, vol):
        self.o, self.s, self.f1, self.f2, self.step, self.v = offset, size, f1, f2, step, vol

    def start(self, mod, data):
        self.begin(mod, data)
        self.cur, self.dir = self.f1, 2
        mod.start(0, data[self.o:self.o + self.s], self.s, rate(self.cur), (self.v << 2) | (self.v >> 4), 0, self.s)

    def update(self):
        if self.dir == 2:
            self.cur += self.step
            if self.cur > self.f2:
                self.cur, self.dir = self.f2, 1
            self.mod.set_freq(0, rate(self.cur))
        elif self.dir == 1:
            self.cur -= self.step
            if self.cur < self.f1:
                self.cur, self.dir = self.f1, 0
            self.mod.set_freq(0, rate(self.cur))
        return True


class Special_Maniac61(Sound):
    def __init__(self, offset, size, f1, f2):
        self.o, self.s, self.f1, self.f2 = offset, size, f1, f2

    def start(self, mod, data):
        self.begin(mod, data)
        self.cur, self.vol = self.f1, 0x3F
        mod.start(0, data[self.o:self.o + self.s], self.s, rate(self.cur), (self.vol << 2) | (self.vol >> 4), 0, self.s)

    def update(self):
        self.cur = (self.cur + 1) & 0xFFFF
        if not (self.cur & 3):
            self.vol = (self.vol - 1) & 0xFF
        if self.cur == self.f2 or self.vol == 0:
            return False
        self.mod.set_freq(0, rate(self.cur))
        self.mod.set_vol(0, ((self.vol << 2) | (self.vol >> 4)) & 0xFF)
        return True


class Special_ManiacPhone(Sound):
    def __init__(self, offset, size, f1, v1, f2, v2, frames, playwidth, loopwidth):
        self.o, self.s = offset, size
        self.f1, self.v1, self.f2, self.v2 = f1, v1, f2, v2
        self.dur, self.playwidth, self.loopwidth = frames, playwidth, loopwidth

    def start(self, mod, data):
        self.begin(mod, data)
        self.soundon()
        self.ticks = self.loop = 0

    def soundon(self):
        d = self.data[self.o:self.o + self.s]
        self.mod.start(0, d, self.s, rate(self.f1), (self.v1 << 1) | (self.v1 >> 5), 0, self.s, -127)
        self.mod.start(1, d, self.s, rate(self.f2), (self.v2 << 1) | (self.v2 >> 5), 0, self.s, 127)

    def update(self):
        if self.loop == self.playwidth:
            self.mod.stop(0)
            self.mod.stop(1)
        if self.loop == self.loopwidth:
            self.loop = 0
            self.soundon()
        self.loop += 1
        self.ticks += 1
        return self.ticks < self.dur


class Special_Maniac46(Sound):
    def __init__(self, offset, size, freq, vol, loopwidth, numloops):
        self.o, self.s, self.f, self.v, self.loopwidth, self.numloops = offset, size, freq, vol, loopwidth, numloops

    def start(self, mod, data):
        self.begin(mod, data)
        self.soundon()
        self.loop = self.loopctr = 0

    def soundon(self):
        self.mod.start(0, self.data[self.o:self.o + self.s], self.s, rate(self.f), (self.v << 2) | (self.v >> 4))

    def update(self):
        self.loop += 1
        if self.loop == self.loopwidth:
            self.loop = 0
            self.loopctr += 1
            if self.loopctr == self.numloops:
                return False
            self.mod.stop(0)
            self.soundon()
        return True


class Special_ManiacTypewriter(Sound):
    def __init__(self, offset, size, freq, vol, numdurs, durations, looped):
        self.o, self.s, self.f, self.v = offset, size, freq, vol
        self.durs, self.looped = list(durations[:numdurs]), looped

    def start(self, mod, data):
        self.begin(mod, data)
        self.soundon()
        self.cur = 0
        self.ticks = self.durs[self.cur]
        self.cur += 1

    def soundon(self):
        self.mod.start(0, self.data[self.o:self.o + self.s], self.s, rate(self.f), (self.v << 2) | (self.v >> 4))

    def update(self):
        self.ticks -= 1
        if not self.ticks:
            if self.cur == len(self.durs):
                if self.looped:
                    self.cur = 0
                else:
                    return False
            self.mod.stop(0)
            self.soundon()
            self.ticks = self.durs[self.cur]
            self.cur += 1
        return True


class Special_Maniac44(Sound):
    STEPS = (0, 2, 2, 3, 4, 8, 15, 2)

    def __init__(self, o1, s1, o2, s2, f1, f2, vol):
        self.o1, self.s1, self.o2, self.s2, self.f1, self.f2, self.v = o1, s1, o2, s2, f1, f2, vol

    def start(self, mod, data):
        self.begin(mod, data)
        self.loopnum, self.step, self.cur = 1, 2, self.f1
        self.soundon(self.o1, self.s1)

    def soundon(self, o, s):
        d = self.data[o:o + s]
        v = (self.v << 1) | (self.v >> 5)
        self.mod.start(0, d, s, rate(self.cur), v, 0, s, -127)
        self.mod.start(1, d, s, rate(self.cur + 3), v, 0, s, 127)

    def update(self):
        self.mod.set_freq(0, rate(self.cur))
        self.mod.set_freq(1, rate(self.cur + 3))
        self.cur -= self.step
        if self.loopnum == 7:
            return self.cur > 0 and BASE // self.cur < 65536
        if self.cur >= self.f2:
            return True
        self.cur = self.f1
        self.loopnum += 1
        self.step = self.STEPS[self.loopnum]
        if self.loopnum == 7:
            self.mod.stop(0)
            self.mod.stop(1)
            self.soundon(self.o2, self.s2)
        return True


class Special_Maniac32(Sound):
    def __init__(self, o1, s1, o2, s2, vol):
        self.o1, self.s1, self.o2, self.s2, self.v = o1, s1, o2, s2, vol

    def start(self, mod, data):
        self.begin(mod, data)
        self.f = [0x02D0, 0x0122, 0x02BC, 0x010E]
        self.st = [-0x0A, 0x0A, -0x05, 0x07]
        d1, d2 = data[self.o1:self.o1 + self.s1], data[self.o2:self.o2 + self.s2]
        mod.start(0, d1, self.s1, rate(self.f[0]), self.v, 0, self.s1, -127)
        mod.start(1, d2, self.s2, rate(self.f[1]), self.v, 0, self.s2, 127)
        mod.start(2, d1, self.s1, rate(self.f[2]), self.v, 0, self.s1, 127)
        mod.start(3, d2, self.s2, rate(self.f[3]), self.v, 0, self.s2, -127)

    def update(self):
        lim = [(0xAA, 0xFA), (0x19A, 0x3B6), (0xAA, 0xFA), (0x19A, 0x3B6)]
        for i in range(4):
            self.f[i] = (self.f[i] + self.st[i]) & 0xFFFF
            lo, hi = lim[i]
            if self.f[i] <= lo:
                self.f[i], self.st[i] = lo, -self.st[i]
            if self.f[i] >= hi:
                self.f[i], self.st[i] = hi, -self.st[i]
        for i in range(4):
            self.mod.set_freq(i, rate(self.f[i]))
        return True


class Special_Zak70(Sound):
    def __init__(self, offset, size, f1, f2, f3, f4, vol):
        self.o, self.s, self.fs, self.v = offset, size, (f1, f2, f3, f4), vol

    def start(self, mod, data):
        self.begin(mod, data)
        d = data[self.o:self.o + self.s]
        for i, (f, pan) in enumerate(zip(self.fs, (-127, 127, 127, -127))):
            mod.start(i, d, self.s, rate(f), self.v, 0, self.s, pan)

    def update(self):
        return True


class Special_Zak101(Special_Zak70):
    def __init__(self, offset, size, f1, f2, f3, f4, vol, dur):
        super().__init__(offset, size, f1, f2, f3, f4, vol)
        self.dur = dur

    def start(self, mod, data):
        super().start(mod, data)
        self.ticks = self.dur

    def update(self):
        self.ticks -= 1
        if not self.ticks:
            return False
        if self.ticks < self.v:
            for i in range(4):
                self.mod.set_vol(i, self.ticks)
        return True


class Special_Zak37(Sound):
    def __init__(self, offset, size, freq, vol):
        self.o, self.s, self.f, self.v = offset, size, freq, vol

    def start(self, mod, data):
        self.begin(mod, data)
        self.vol = self.v << 2
        mod.start(0, data[self.o:self.o + self.s], self.s, rate(self.f), self.vol, 0, self.s)

    def update(self):
        self.vol -= 1
        if not self.vol:
            return False
        self.mod.set_vol(0, self.vol)
        return True


class Special_ZakAirplane(Sound):
    def __init__(self, offset, size, f1, f2):
        self.o, self.s, self.f1, self.f2 = offset, size, f1, f2

    def start(self, mod, data):
        self.begin(mod, data)
        self.cur, self.vol, self.ticks = self.f1, 0x3F, 0
        mod.start(0, data[self.o:self.o + self.s], self.s, rate(self.cur), (self.vol << 2) | (self.vol >> 4), 0, self.s)

    def update(self):
        self.ticks += 1
        if self.ticks < 4:
            return True
        self.ticks = 0
        if self.cur == self.f2:
            self.vol -= 1
            if self.vol == 0:
                return False
            self.mod.set_vol(0, (self.vol << 2) | (self.vol >> 4))
        else:
            self.cur += 1 if self.f1 < self.f2 else -1
            self.mod.set_freq(0, rate(self.cur))
        return True


class Special_Zak71(Sound):
    def __init__(self, offset, size):
        self.o, self.s = offset, size

    def start(self, mod, data):
        self.begin(mod, data)
        self.f = [0x00C8, 0x0190, 0x0320, 0x0640]
        self.vol = 0x78
        d = data[self.o:self.o + self.s]
        for i, pan in enumerate((-127, 127, 127, -127)):
            mod.start(i, d, self.s, rate(self.f[i]), min((self.vol >> 1) + 3, 0x32), 0, self.s, pan)

    def update(self):
        for i, step in enumerate((0x14, 0x1E, 0x32, 0x50)):
            self.f[i] += step
            self.mod.set_freq(i, rate(self.f[i]))
        self.vol -= 1
        if self.vol == 0:
            return False
        for i in range(4):
            self.mod.set_vol(i, min((self.vol >> 1) + 3, 0x32))
        return True


class Special_Zak99(Sound):
    def __init__(self, offset, size, f1, f2, vol):
        self.o, self.s, self.f1, self.f2, self.v = offset, size, f1, f2, vol

    def start(self, mod, data):
        self.begin(mod, data)
        self.cur = self.f1
        mod.start(0, data[self.o:self.o + self.s], self.s, rate(self.cur), (self.v << 2) | (self.v >> 4), 0, self.s)
        self.bendrate, self.bendctr, self.holdctr = 8, 100, 30

    def update(self):
        if self.cur >= self.f2:
            self.mod.set_freq(0, rate(self.cur))
            self.cur -= self.bendrate
            self.bendctr = (self.bendctr - 1) & 0xFFFF
            if self.bendctr:
                return True
            self.bendrate = max(2, self.bendrate - 1)
        else:
            self.holdctr -= 1
            if not self.holdctr:
                return False
        return True


class Special_Zak54(Sound):
    def __init__(self, o1, s1, o2, s2, freq):
        self.o1, self.s1, self.o2, self.s2, self.f = o1, s1, o2, s2, freq

    def start(self, mod, data):
        self.begin(mod, data)
        self.vol = 0xFC
        mod.start(0, data[self.o1:self.o1 + self.s1], self.s1, rate(self.f), self.vol, 0, self.s1)
        self.loop = self.s1 * self.f * 60 // BASE

    def update(self):
        if not self.loop:
            self.vol -= 1
            if not self.vol:
                return False
            self.mod.set_vol(0, self.vol)
        else:
            self.loop -= 1
            if not self.loop:
                self.mod.stop(0)
                self.mod.start(0, self.data[self.o2:self.o2 + self.s2], self.s2, rate(self.f), self.vol, 0, self.s2)
        return True


class Special_Zak110(Sound):
    nchan = 2

    def __init__(self, o1, s1, o2, s2, f1, f2):
        self.o1, self.s1, self.o2, self.s2, self.f1, self.f2 = o1, s1, o2, s2, f1, f2

    def start(self, mod, data):
        self.begin(mod, data)
        self.loopnum, self.vol, self.beep = 0, 0x1500, 0

    def update(self):
        vol = ((self.vol >> 7) & 0x7E) | ((self.vol >> 15) & 1)
        self.beep += 1
        b = self.beep & 3
        if b == 0:
            self.mod.stop(0)
        elif b == 1:
            self.mod.start(0, self.data[self.o1:self.o1 + self.s1], self.s1, rate(self.f1), vol, 0, self.s1, -127)
        else:
            self.mod.set_vol(0, vol)
        b = self.beep & 7
        if b == 0:
            self.mod.stop(1)
        elif b == 1:
            self.mod.start(1, self.data[self.o2:self.o2 + self.s2], self.s2, rate(self.f2), vol, 0, self.s2, 127)
        else:
            self.mod.set_vol(1, vol)
        if self.loopnum == 0:
            self.vol += 0x80
            if self.vol == 0x4000:
                self.vol, self.loopnum = 0x3F00, 1
        elif self.loopnum == 1:
            self.vol -= 0x20
            if self.vol == 0x2000:
                self.loopnum = 2
        return True


class Special_Zak32(Sound):
    def __init__(self, o1, o2, s1, s2):
        self.o1, self.o2, self.s1, self.s2 = o1, o2, s1, s2

    def start(self, mod, data):
        self.begin(mod, data)
        self.loopnum, self.mod_, self.f = 1, -4, 0x00C8
        d = data[self.o1:self.o1 + self.s1]
        mod.start(0, d, self.s1, rate(self.f), 0x7F, 0, self.s1, -127)
        mod.start(1, d, self.s1, rate(self.f + 3), 0x7F, 0, self.s1, 127)

    def update(self):
        if self.loopnum < 7:
            self.mod.set_freq(0, rate(self.f))
            self.mod.set_freq(1, rate(self.f + 3))
            self.f += self.mod_
            if self.f <= 0x80:
                self.mod_ = -self.mod_
            elif self.f >= 0xC8:
                self.mod_ = -self.mod_
                self.loopnum += 1
                if self.loopnum == 7:
                    self.f, self.mod_ = 0x00C8, 2
            return True
        if self.loopnum == 7:
            self.mod.stop(0)
            self.mod.stop(1)
            d = self.data[self.o2:self.o2 + self.s2]
            self.mod.start(0, d, self.s2, rate(self.f), 0x7F, 0, self.s2, -127)
            self.mod.start(1, d, self.s2, rate(self.f + 3), 0x7F, 0, self.s2, 127)
            self.loopnum += 1
        else:
            self.mod.set_freq(0, rate(self.f))
            self.mod.set_freq(1, rate(self.f + 3))
        self.f -= self.mod_
        return self.f > 0


class Special_Zak52(Sound):
    def __init__(self, offset, size):
        self.o, self.s = offset, size

    def start(self, mod, data):
        self.begin(mod, data)
        self.cur = 0x0312
        mod.start(0, data[self.o:self.o + self.s], self.s, rate(self.cur), 0xFF, 0, self.s, -127)

    def update(self):
        vol = min((self.cur - 0xC8) >> 3, 0x3F)
        vol = (vol << 2) | (vol >> 4)
        self.mod.set_freq(0, rate(self.cur))
        self.mod.set_vol(0, vol)
        self.cur -= 1
        return self.cur >= 0x107


class Special_Zak61(Sound):
    """Teleport out; Zak62 is the same sweep the other way."""
    start_freq, step, limit, up = 0x01F4, -4, 0x80, False

    def __init__(self, offset, size):
        self.o, self.s = offset, size

    def start(self, mod, data):
        self.begin(mod, data)
        self.loop, self.cur = 1, self.start_freq
        d = data[self.o:self.o + self.s]
        mod.start(0, d, self.s, rate(self.cur), 0x7F, 0, self.s, -127)
        mod.start(1, d, self.s, rate(self.cur), 0, 0, self.s, 127)

    def volume(self, freq):
        return freq - 0x76

    def update(self):
        freq = (self.loop << 4) + self.cur
        vol = min(self.volume(freq), 0x3F)
        vol = ((vol << 1) | (vol >> 5)) & 0xFF
        if self.loop in (0, 1):
            self.mod.set_freq(self.loop, rate(freq))
            self.mod.set_vol(self.loop, vol)
        self.loop = (self.loop + 1) & 3
        if not self.loop:
            self.cur += self.step
            if (self.cur >= self.limit) if self.up else (self.cur <= self.limit):
                return False
        return True


class Special_Zak62(Special_Zak61):
    start_freq, step, limit, up = 0x0080, 4, 0x01F4, True

    def volume(self, freq):
        return 0x0200 - freq


class Special_Zak82(Sound):
    def __init__(self, offset, size):
        self.o, self.s = offset, size

    def start(self, mod, data):
        self.begin(mod, data)
        self.loop, self.playctr = 0, 240
        self.w = [76, 10000, 10000, 10000]
        mod.start(0, data[self.o:self.o + 2000], 2000, rate(0x0479), 0xFF, 0, 2000)

    def update(self):
        w = self.w
        w[0] -= 1
        if not w[0]:
            w[0] = 10000
            self.mod.stop(0)
        else:
            w[1] -= 1
            if not w[1]:
                w[1] = 10000
                self.mod.stop(0)
            else:
                w[2] -= 1
                if not w[2]:
                    w[2] = 10000
                    self.mod.stop(2)
                else:
                    w[3] -= 1
                    if not w[3]:
                        w[3] = 10000
                        self.mod.stop(1)
                        self.mod.stop(3)
        self.playctr -= 1
        if self.playctr:
            return True
        self.loop += 1
        o = self.o
        if self.loop == 1:
            d = self.data[o + 0x07D0:o + 0x07D0 + 6300]
            self.mod.start(0, d, 6300, rate(0x0479), 0x7F, 0, 6300, -127)
            w[1], self.playctr = 241, 10
        elif self.loop == 2:
            d = self.data[o + 0x206C:o + 0x206C + 6292]
            self.mod.start(2, d, 6292, rate(0x0384), 0x7F, 0, 6292, 127)
            w[2], self.playctr = 189, 20
        elif self.loop == 3:
            d = self.data[o + 0x07D0:o + 0x07D0 + 6300]
            self.mod.start(1, d, 6300, rate(0x01E0), 0x7F, 0, 6300, 127)
            self.mod.start(3, d, 6300, rate(0x01E0), 0x7F, 0, 6300, -127)
            w[3], self.playctr = 101, 120
        else:
            return False
        return True


class Special_Zak86(Sound):
    def __init__(self, offset, size):
        self.o, self.s = offset, size

    def ding(self):
        o = self.o + 0x2B8E
        self.mod.start(0, self.data[o:o + 32], 32, rate(0x0096), 0, 0, 32, 0)
        self.mode, self.vol, self.volmod = 0, 0, 16

    def start(self, mod, data):
        self.begin(mod, data)
        self.ding()

    def update(self):
        if self.mode == 0:
            self.mod.set_vol(0, ((self.vol << 2) | (self.vol >> 4)) & 0xFF)
            if self.vol + self.volmod > 0:
                self.vol += self.volmod
                if self.vol > 0x3F:
                    self.vol, self.volmod = 0x3F, -4
                return True
            self.mod.stop(0)
            self.mode = 1
            self.mod.start(0, self.data[self.o:self.o + 0x2B8E], 0x2B8E, rate(0x0152), 0x3F)
            self.volmod = 100
        elif self.mode == 1:
            self.volmod -= 1
            if not self.volmod:
                self.ding()
        return True


class Special_Zak98(Sound):
    def __init__(self, offset, size):
        self.o, self.s = offset, size

    def start(self, mod, data):
        self.begin(mod, data)
        self.f = [0x1E0, 0x3E8, 0x200, 0x408]
        self.v = [0x3F] * 4
        self.fmod, self.vmod = 4, [-2, -1]
        d = data[self.o:self.o + self.s]
        for i, pan in enumerate((-127, 127, 127, -127)):
            mod.start(i, d, self.s, rate(self.f[i]), self.v[i], 0, self.s, pan)

    def update(self):
        minvol = (0x2E, 0x32)
        for i in range(4):
            self.mod.set_freq(i, rate(self.f[i]))
            self.mod.set_vol(i, self.v[i])
        for i in range(2):
            self.v[i] += self.vmod[i]
            if self.v[i] > 0x3F:
                self.v[i], self.vmod[i] = 0x3F, -self.vmod[i]
            elif self.v[i] < minvol[i]:
                self.v[i], self.vmod[i] = minvol[i], -self.vmod[i]
            self.v[i + 2] = self.v[i]
        self.f[0] += self.fmod
        if self.f[0] > 0x2BC:
            self.f[0], self.fmod = 0x2BC, -self.fmod
        elif self.f[0] < 0x1E0:
            self.f[0], self.fmod = 0x1E0, -self.fmod
        self.f[2] = self.f[0] + 0x20
        return True


class Music(Sound):
    """A music track: up to four note lists, instruments with volume envelopes."""

    def __init__(self, instoff, voloff, c1, c2, c3, c4, sampoff, looped):
        self.instoff, self.voloff, self.sampoff, self.looped = instoff, voloff, sampoff, looped
        self.chan_init = (c1, c2, c3, c4)

    def start(self, mod, data):
        self.begin(mod, data)
        self.ch = [dict(ptr_i=p, ptr=p, volbase=0, volptr=0, chan=0, dur=0, ticks=0) for p in self.chan_init]
        self.update()

    def note(self, c):
        """Decode the note at c's pointer: (period, duration, paula channel, instrument)."""
        d, p = self.data, c["ptr"]
        return be16(d, p + 2), be16(d, p + 4), be16(d, p + 6) & 3, be16(d, p + 8)

    def instrument(self, inst):
        d, base = self.data, self.instoff + (inst << 5)
        return dict(volbase=self.voloff + (be16(d, base) << 9),
                    offset=be16(d, base + 0x14), length=be16(d, base + 0x18),
                    loopoffset=be16(d, base + 0x16), looplen=be16(d, base + 0x10))

    def update(self):
        d = self.data
        done = 0
        for c in self.ch:
            if c["dur"]:
                c["dur"] -= 1
                if not c["dur"]:
                    self.mod.stop(c["chan"])
                else:
                    self.mod.set_vol(c["chan"], be16(d, c["volbase"] + (c["volptr"] << 1)) & 0xFF)
                    c["volptr"] = (c["volptr"] + 1) & 0xFF
                    if c["volptr"] == 0:
                        self.mod.stop(c["chan"])
                        c["dur"] = 0
            if not c["ptr"]:
                done += 1
                continue
            if be16(d, c["ptr"]) <= c["ticks"]:
                if be16(d, c["ptr"] + 2) == 0xFFFF:
                    if self.looped:
                        c["ptr"], c["ticks"] = c["ptr_i"], 0
                        if be16(d, c["ptr"]) > 0:
                            c["ticks"] += 1
                            continue
                    else:
                        c["ptr"] = 0
                        done += 1
                        continue
                period, dur, chan, inst = self.note(c)
                ins = self.instrument(inst)
                c["volbase"], c["volptr"], c["chan"] = ins["volbase"], 0, chan
                if c["dur"]:
                    self.mod.stop(chan)
                c["dur"] = dur
                vol = be16(d, c["volbase"]) & 0xFF
                c["volptr"] = 1
                s = self.sampoff
                sample = d[s + ins["offset"]:s + ins["offset"] + ins["length"]] + \
                    d[s + ins["loopoffset"]:s + ins["loopoffset"] + ins["looplen"]]
                pan = -127 if chan in (0, 3) else 127
                self.mod.start(chan, sample, len(sample), BASE // period, vol, ins["length"],
                               ins["length"] + ins["looplen"], pan, period=period, inst=inst)
                c["ptr"] += 16
            c["ticks"] += 1
        return done != 4


RECIPES = {
    0x8FAB08C4: ("SingleLooped", (0x006C, 0x2B58, 0x016E, 0x3F,)),  # Maniac 17
    0xB673160A: ("SingleLooped", (0x006C, 0x1E78, 0x01C2, 0x1E,)),  # Maniac 38
    0x4DB1D0B2: ("MultiLooped", (0x0072, 0x1BC8, 0x023D, 0x3F, 0x0224, 0x3F,)),  # Maniac 20
    0x754D75EF: ("Single", (0x0076, 0x0738, 0x01FC, 0x3F,)),  # Maniac 10
    0x6E3454AF: ("Single", (0x0076, 0x050A, 0x017C, 0x3F,)),  # Maniac 12
    0x92F0BBB6: ("Single", (0x0076, 0x3288, 0x012E, 0x3F,)),  # Maniac 41
    0xE1B13982: ("MultiLoopedDuration", (0x0078, 0x0040, 0x007C, 0x3F, 0x007B, 0x3F, 0x001E,)),  # Maniac 21
    0x288B16CF: ("MultiLoopedDuration", (0x007A, 0x0040, 0x007C, 0x3F, 0x007B, 0x3F, 0x000A,)),  # Maniac 11
    0xA7565268: ("MultiLoopedDuration", (0x007A, 0x0040, 0x00F8, 0x3F, 0x00F7, 0x3F, 0x000A,)),  # Maniac 19
    0x7D419BFC: ("MultiLoopedDuration", (0x007E, 0x0040, 0x012C, 0x3F, 0x0149, 0x3F, 0x001E,)),  # Maniac 22
    0x1B52280C: ("Single", (0x0098, 0x0A58, 0x007F, 0x32,)),  # Maniac 6
    0x38D4A810: ("Single", (0x0098, 0x2F3C, 0x0258, 0x32,)),  # Maniac 7
    0x09F98FC2: ("Single", (0x0098, 0x0A56, 0x012C, 0x32,)),  # Maniac 16
    0x90440A65: ("Single", (0x0098, 0x0208, 0x0078, 0x28,)),  # Maniac 28
    0x985C76EF: ("Single", (0x0098, 0x0D6E, 0x00C8, 0x32,)),  # Maniac 30
    0x76156137: ("Single", (0x0098, 0x2610, 0x017C, 0x39,)),  # Maniac 39
    0x5D95F88C: ("Single", (0x0098, 0x0A58, 0x007F, 0x1E,)),  # Maniac 65
    0x92D704EA: ("SingleLooped", (0x009C, 0x29BC, 0x012C, 0x3F, 0x1BD4, 0x0DE8,)),  # Maniac 15
    0x92F5513C: ("Single", (0x009E, 0x0DD4, 0x01F4, 0x3F,)),  # Maniac 13
    0xCC2F3B5A: ("Single", (0x009E, 0x00DE, 0x01AC, 0x3F,)),  # Maniac 43
    0x153207D3: ("Single", (0x009E, 0x0E06, 0x02A8, 0x3F,)),  # Maniac 67
    0xC4F370CE: ("Single", (0x00AE, 0x0330, 0x01AC, 0x3F,)),  # Maniac 8
    0x928C4BAC: ("Single", (0x00AE, 0x08D6, 0x01AC, 0x3F,)),  # Maniac 9
    0x62D5B11F: ("Single", (0x00AE, 0x165C, 0x01CB, 0x3F,)),  # Maniac 27
    0x3AB22CB5: ("Single", (0x00AE, 0x294E, 0x012A, 0x3F,)),  # Maniac 62
    0x2D70BBE9: ("SingleLoopedPitchbend", (0x00B4, 0x1702, 0x03E8, 0x0190, 0x3F, 5,)),  # Maniac 64
    0xFA4C1B1C: ("Special_Maniac69", (0x00B2, 0x1702, 0x0190, 0x3F,)),  # Maniac 69
    0x19D50D67: ("Special_ManiacDing", (0x00B6, 0x0020, 0x00C8, 16, 2,)),  # Maniac 14
    0x3E6FBE15: ("Special_ManiacTentacle", (0x00B2, 0x0010, 0x007C, 0x016D, 1,)),  # Maniac 25
    0x5305753C: ("Special_ManiacTentacle", (0x00B2, 0x0010, 0x007C, 0x016D, 7,)),  # Maniac 36
    0x28895106: ("Special_Maniac59", (0x00C0, 0x00FE, 0x00E9, 0x0111, 4, 0x0A,)),  # Maniac 59
    0xB641ACF6: ("Special_Maniac61", (0x00C8, 0x0100, 0x00C8, 0x01C2,)),  # Maniac 61
    0xE1A91583: ("Special_ManiacPhone", (0x00D0, 0x0040, 0x007C, 0x3F, 0x007B, 0x3F, 0x3C, 5, 6,)),  # Maniac 23
    0x64816ED5: ("Special_ManiacPhone", (0x00D0, 0x0040, 0x00BE, 0x37, 0x00BD, 0x37, 0x3C, 5, 6,)),  # Maniac 24
    0x639D72C2: ("Special_Maniac46", (0x00D0, 0x10A4, 0x0080, 0x3F, 0x28, 3,)),  # Maniac 46
    0xE8826D92: ("Special_ManiacTypewriter", (0x00EC, 0x025A, 0x023C, 0x3F, 8, b"\x20\x41\x04\x21\x08\x10\x13\x07", True,)),  # Maniac 45
    0xEDFF3D41: ("Single", (0x00F8, 0x2ADE, 0x01F8, 0x3F,)),  # Maniac 42
    0x15606D06: ("Special_Maniac32", (0x0148, 0x0020, 0x0168, 0x0020, 0x3F,)),  # Maniac 32
    0x753EAFE3: ("Special_Maniac44", (0x017C, 0x0010, 0x018C, 0x0020, 0x00C8, 0x0080, 0x3F,)),  # Maniac 44
    0xB1AB065C: ("Music", (0x0032, 0x00B2, 0x08B2, 0x1222, 0x1A52, 0x23C2, 0x3074, False,)),  # Maniac 50
    0x091F5D9C: ("Music", (0x0032, 0x0132, 0x0932, 0x1802, 0x23D2, 0x3EA2, 0x4F04, False,)),  # Maniac 58
    0x8E2C8AB3: ("SingleLooped", (0x005C, 0x0F26, 0x0168, 0x3C,)),  # Zak 41
    0x3792071F: ("SingleLooped", (0x0060, 0x1A18, 0x06A4, 0x3F,)),  # Zak 88
    0xF192EDE9: ("SingleLooped", (0x0062, 0x0054, 0x01FC, 0x1E,)),  # Zak 68
    0xC43B0245: ("Special_Zak70", (0x006C, 0x166E, 0x00C8, 0x0190, 0x0320, 0x0640, 0x32,)),  # Zak 70
    0xCEB51670: ("SingleLooped", (0x00AC, 0x26DC, 0x012C, 0x3F,)),  # Zak 42
    0x10347B51: ("SingleLooped", (0x006C, 0x00E0, 0x0594, 0x3F,)),  # Zak 18
    0x9D2FADC0: ("MultiLooped", (0x0072, 0x1FC8, 0x016A, 0x3F, 0x01CE, 0x3F,)),  # Zak 80
    0xFAD2C676: ("MultiLooped", (0x0076, 0x0010, 0x0080, 0x3F, 0x0090, 0x3B,)),  # Zak 40
    0x01508B48: ("Single", (0x0076, 0x0D8C, 0x017C, 0x3F,)),  # Zak 90
    0x9C18DC46: ("Single", (0x0076, 0x0D8C, 0x015E, 0x3F,)),  # Zak 91
    0xF98F7EAC: ("Single", (0x0076, 0x0D8C, 0x0140, 0x3F,)),  # Zak 92
    0xC925FBEF: ("MultiLoopedDuration", (0x0080, 0x0010, 0x0080, 0x3F, 0x0090, 0x3B, 0x0168,)),  # Zak 53
    0xCAB35257: ("Special_Zak101", (0x00DA, 0x425C, 0x023C, 0x08F0, 0x0640, 0x0478, 0x3F, 0x012C,)),  # Zak 101
    0xA31FE4FD: ("Single", (0x0094, 0x036A, 0x00E1, 0x3F,)),  # Zak 97
    0x0A1AE0F5: ("Single", (0x009E, 0x0876, 0x0168, 0x3F,)),  # Zak 5
    0xD01A66CB: ("Single", (0x009E, 0x04A8, 0x0168, 0x3F,)),  # Zak 47
    0x5497B912: ("Single", (0x009E, 0x0198, 0x01F4, 0x3F,)),  # Zak 39
    0x2B50362F: ("Single", (0x009E, 0x09B6, 0x023D, 0x3F,)),  # Zak 67
    0x7BFB6E72: ("Single", (0x009E, 0x0D14, 0x0078, 0x3F,)),  # Zak 69
    0xB803A792: ("Single", (0x009E, 0x2302, 0x02BC, 0x3F,)),  # Zak 78
    0x7AB82E39: ("SingleLooped", (0x00A0, 0x2A3C, 0x016E, 0x3F, 0x1018, 0x1A24,)),  # Zak 100
    0x28057CEC: ("Single", (0x0098, 0x0FEC, 0x0140, 0x32,)),  # Zak 63
    0x1180A2FC: ("Single", (0x0098, 0x0F06, 0x0190, 0x32,)),  # Zak 64
    0x12616755: ("Single", (0x0098, 0x14C8, 0x023C, 0x14,)),  # Zak 9
    0x642723AA: ("Special_Zak37", (0x00A2, 0x1702, 0x01F4, 0x3F,)),  # Zak 37
    0xDEE56848: ("Single", (0x009A, 0x0F86, 0x0100, 0x3F,)),  # Zak 93
    0xF9BE27B8: ("Special_Zak37", (0x011C, 0x1704, 0x0228, 0x3F,)),  # Zak 113
    0xC73487B2: ("Single", (0x00B0, 0x18BA, 0x0478, 0x3F,)),  # Zak 81
    0x32D8F925: ("Single", (0x00B0, 0x2E46, 0x00F0, 0x3F,)),  # Zak 94
    0x988C83A5: ("Single", (0x00B0, 0x0DE0, 0x025B, 0x3F,)),  # Zak 106
    0x8F1E3B3D: ("Single", (0x00B0, 0x05FE, 0x04E2, 0x3F,)),  # Zak 107
    0x0A2A7646: ("Single", (0x00B0, 0x36FE, 0x016E, 0x3F,)),  # Zak 43
    0x6F1FC435: ("Single", (0x00B0, 0x2808, 0x044C, 0x3F,)),  # Zak 108
    0x870EFC29: ("SingleLoopedPitchbend", (0x00BA, 0x0100, 0x03E8, 0x00C8, 0x3F, 3,)),  # Zak 55
    0xED773699: ("Special_ManiacDing", (0x00B4, 0x0020, 0x012C, 8, 4,)),  # Zak 3
    0x0BF59774: ("Special_ZakStereoDing", (0x00BE, 0x0020, 0x00F8, 0x00F7, 8, 1,)),  # Zak 72
    0x656FFEDE: ("Special_ZakStereoDing", (0x00BE, 0x0020, 0x00C4, 0x00C3, 8, 1,)),  # Zak 73
    0xFC4D41E5: ("Special_ZakStereoDing", (0x00BE, 0x0020, 0x00A5, 0x00A4, 8, 1,)),  # Zak 74
    0xC0DD2089: ("Special_ZakStereoDing", (0x00BE, 0x0020, 0x009C, 0x009B, 8, 1,)),  # Zak 75
    0x627DFD92: ("Special_ZakStereoDing", (0x00BE, 0x0020, 0x008B, 0x008A, 8, 1,)),  # Zak 76
    0x703E05C1: ("Special_ZakStereoDing", (0x00BE, 0x0020, 0x007C, 0x007B, 8, 1,)),  # Zak 77
    0xB0F77006: ("Special_Zak52", (0x00B0, 0x01BC,)),  # Zak 52
    0x5AE9D6A7: ("Special_ZakAirplane", (0x00CA, 0x22A4, 0x0113, 0x0227,)),  # Zak 109
    0xABE0D3B0: ("Special_ZakAirplane", (0x00CE, 0x22A4, 0x0227, 0x0113,)),  # Zak 105
    0x788CC749: ("Special_Zak71", (0x00C8, 0x0B37,)),  # Zak 71
    0x2E2AB1FA: ("Special_Zak99", (0x00D4, 0x04F0, 0x0FE3, 0x0080, 0x3F,)),  # Zak 99
    0x1304CF20: ("Special_ManiacTypewriter", (0x00DC, 0x0624, 0x023C, 0x3C, 2, b"\x14\x11", False,)),  # Zak 79
    0xAE68ED91: ("Special_Zak54", (0x00D4, 0x1A25, 0x1E1E, 0x0B80, 0x01F4,)),  # Zak 54
    0xA4F40F97: ("Special_Zak61", (0x00E4, 0x0020,)),  # Zak 61
    0x348F85CE: ("Special_Zak62", (0x00E4, 0x0020,)),  # Zak 62
    0xD473AB86: ("Special_ManiacTypewriter", (0x0122, 0x03E8, 0x00BE, 0x3F, 7, b"\x0F\x0B\x04\x0F\x1E\x0F\x66", False,)),  # Zak 46
    0x84A0BA90: ("Special_Zak110", (0x0126, 0x0040, 0x0136, 0x0080, 0x007C, 0x0087,)),  # Zak 110
    0x92680D9F: ("Special_Zak32", (0x0140, 0x0150, 0x0010, 0x0010,)),  # Zak 32
    0xABFFDB02: ("Special_Zak86", (0x01A2, 0x2BAE,)),  # Zak 86
    0x41045447: ("Special_Zak98", (0x017A, 0x0020,)),  # Zak 98
    0xC8EEBD34: ("Special_Zak82", (0x01A6, 0x3900,)),  # Zak 82
    0x42F9469F: ("Music", (0x05F6, 0x0636, 0x0456, 0x0516, 0x05D6, 0x05E6, 0x0A36, True,)),  # Zak 96
    0x038BBD78: ("Music", (0x054E, 0x05CE, 0x044E, 0x04BE, 0x052E, 0x053E, 0x0BCE, True,)),  # Zak 85
    0x06FFADC5: ("Music", (0x0626, 0x0686, 0x0446, 0x04F6, 0x0606, 0x0616, 0x0C86, True,)),  # Zak 87
    0xCE20ECF0: ("Music", (0x0636, 0x0696, 0x0446, 0x0576, 0x0616, 0x0626, 0x0E96, True,)),  # Zak 114
    0xBDA01BB6: ("Music", (0x0678, 0x06B8, 0x0458, 0x0648, 0x0658, 0x0668, 0x0EB8, False,)),  # Zak 33
    0x59976529: ("Music", (0x088E, 0x092E, 0x048E, 0x05EE, 0x074E, 0x07EE, 0x112E, True,)),  # Zak 49
    0xED1EED02: ("Music", (0x08D0, 0x0950, 0x0440, 0x07E0, 0x08B0, 0x08C0, 0x1350, False,)),  # Zak 112
    0x5A16C037: ("Music", (0x634A, 0x64CA, 0x049A, 0x18FA, 0x398A, 0x511A, 0x6CCA, False,)),  # Zak 95
}

CLASSES = {name: cls for name, cls in globals().items() if isinstance(cls, type) and issubclass(cls, Sound)}


def identify(resource):
    """Return (recipe name, Sound object) for a sound resource, or (None, None)."""
    code_size = be16(resource, 8)
    crc = zlib.crc32(resource[10:10 + code_size])
    if crc not in RECIPES:
        return None, None
    name, args = RECIPES[crc]
    return name, CLASSES[name](*args)
