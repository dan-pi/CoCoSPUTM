#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""The far end of the fast emulator's MIDI cable: a Roland MT-32 that listens, but doesn't sound.

It takes what the game sent (fastsim.FastEngine(midi=True).midi_bytes(): (frame, byte)), checks it
as the machine would (every Roland SysEx's checksum, bytes lost or out of place, notes left on, more
at once than 32 partials could play at one each), keeps the display's text and the timbres' memory,
and writes it all as a MIDI file. That can be played on an MT-32, or on Munt, which needs the
machine's ROMs: they are Roland's, and not here.

    import mt32
    heard = mt32.Mt32(r.midi_bytes())
    print(heard.report()); heard.save("tune.mid")
"""
import struct

LENGTH = {0x8: 2, 0x9: 2, 0xA: 2, 0xB: 2, 0xC: 1, 0xD: 1, 0xE: 2}
FPS = 60
DISPLAY, RESET = 0x200000, 0x7F0000


class Mt32:
    def __init__(self, stream):
        self.events = []             # (frame, bytes): whole messages
        self.faults = []
        self.sysex, self.text, self.memory = 0, [], {}
        self.on, self.most, self.notes, self.programs = {}, 0, 0, set()
        status, data, block = None, [], None
        for frame, b in stream:
            if b >= 0xF8:
                continue                                  # (real time)
            if block is not None:
                if b < 0x80:
                    block.append(b)
                    continue
                if b == 0xF7:
                    self.exclusive(frame, bytes(block))
                else:
                    self.faults.append((frame, f"a SysEx cut short by ${b:02X}"))
                block = None
                if b == 0xF7:
                    continue
            if b == 0xF0:
                if data:
                    self.faults.append((frame, f"a message of ${status:02X} cut short"))
                status, data, block = None, [], []
            elif b >= 0x80:
                if data:
                    self.faults.append((frame, f"a message of ${status:02X} cut short"))
                status, data = (b if b < 0xF0 else None), []
            elif status is None:
                self.faults.append((frame, f"${b:02X} belongs to nothing"))
            else:
                data.append(b)
                if len(data) == LENGTH[status >> 4]:
                    self.message(frame, status, data)
                    data = []

    def exclusive(self, frame, block):
        """Roland's: 41 device 16 12 address(3) data checksum"""
        self.sysex += 1
        self.events.append((frame, b"\xF0" + block + b"\xF7"))
        if len(block) < 9 or block[0] != 0x41 or block[2] != 0x16 or block[3] != 0x12:
            self.faults.append((frame, f"not an MT-32's SysEx: {block[:8].hex(' ')}"))
            return
        address, data = int.from_bytes(block[4:7], "big"), block[7:-1]
        if sum(block[4:]) & 0x7F:
            self.faults.append((frame, f"SysEx to {address:06X}: a wrong checksum"))
            return
        if address >> 16 == RESET >> 16:
            self.memory.clear()
        elif address & 0xFF0000 == DISPLAY:
            self.text.append((frame, data.decode("latin1").rstrip()))
        else:
            at = (block[4] << 14) + (block[5] << 7) + block[6]
            self.memory.update(enumerate(data, at))

    def message(self, frame, status, data):
        self.events.append((frame, bytes([status] + data)))
        kind, channel = status >> 4, status & 15
        if kind == 9 and data[1]:
            self.notes += 1
            self.on[channel, data[0]] = frame
            self.most = max(self.most, len(self.on))
        elif kind == 8 or kind == 9:
            self.on.pop((channel, data[0]), None)
        elif kind == 0xB and data[0] in (120, 121, 123):
            self.on = {k: v for k, v in self.on.items() if k[0] != channel}
        elif kind == 0xC:
            self.programs.add((channel + 1, data[0]))

    def report(self):
        lines = [f"{self.notes} notes, at most {self.most} at once; {self.sysex} SysEx "
                 f"({len(self.memory)} bytes of the MT-32 set); {len(self.programs)} programs",
                 *(f"display at {f / FPS:.1f} s: {t}" for f, t in self.text)]
        if self.most > 32:
            lines.append("more notes than the MT-32 has partials")
        if self.on:
            lines.append(f"{len(self.on)} notes still on at the end")
        return "\n".join(lines + [f"FAULT at frame {f}: {t}" for f, t in self.faults])

    def save(self, path, start=None):
        """A MIDI file, 60 ticks a second (30 to a beat of half a second)"""
        def number(n):
            out = [n & 0x7F]
            while n := n >> 7:
                out.insert(0, n & 0x7F | 0x80)
            return bytes(out)
        track = bytearray(b"\x00\xFF\x51\x03" + (500000).to_bytes(3, "big"))
        last = self.events[0][0] if start is None and self.events else start or 0
        for frame, m in self.events:
            track += number(max(0, frame - last))
            last = max(last, frame)
            track += b"\xF0" + number(len(m) - 1) + m[1:] if m[0] == 0xF0 else m
        track += b"\x00\xFF\x2F\x00"
        with open(path, "wb") as f:
            f.write(b"MThd" + struct.pack(">IHHH", 6, 0, 1, 30) + b"MTrk" + struct.pack(">I", len(track)) + track)
