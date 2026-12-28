# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""SCUMM v4 scripts: walk the instructions, find the strings and the jumps, and
put other strings in (passgerman.py). It follows script_v3's opcodes; what it
doesn't know raises DataError rather than guess.
"""
import struct

from v4data import DataError

W, B = "w", "b"
PRINT = {0: "ww", 1: "b", 2: "w", 3: "ww", 4: "", 6: "", 7: "", 15: "s"}
VERB = {1: "w", 2: "s", 3: "b", 4: "b", 5: "ww", 6: "", 7: "", 8: "", 9: "", 16: "b", 17: "",
        18: "b", 19: "", 20: "w", 22: "wb", 23: "b"}
ROOM = {1: "ww", 2: "ww", 3: "ww", 4: "ww", 5: "", 6: "", 8: "bbb", 9: "bb", 10: "w"}
CURSOR = {10: "bb", 11: "bbb", 12: "b", 13: "b"}
STRING = {1: "bs", 2: "bb", 3: "bbb", 4: "rbb", 5: "bb"}
#  opcode & mask: (arguments, a result first, a jump last)
SIMPLE = {}


def _simple(mask, args, *codes, res=False, jump=False):
    for c in codes:
        SIMPLE[mask, c] = (args, res, jump)


_simple(0x7F, "b", 2, 0x0C + 0x10, 0x3C, 0x52, 0x60, 0x62, 0x72)
_simple(0x7F, "w", 0x12, 0x32, 0x50, 0x6B, 0x6E)
_simple(0x7F, "b", 3, 6, 0x16, 0x22, 0x31, 0x3B, 0x56, 0x67, 0x68, 0x6C, 0x71, 0x7B, 0x7C, res=True)
_simple(0x7F, "w", 0x10, 0x23, 0x43, 0x63, 0x66, 0x17, 0x57, 0x1B, 0x5B, 0x1A, 0x3A, 0x5A, res=True)
_simple(0x7F, "w", 4, 8, 0x38, 0x44, 0x48, 0x78, res=True, jump=True)
_simple(0xFF, "", 0x28, 0xA8, res=True, jump=True)
_simple(0xFF, "", 0x46, 0xC6, 0x2B, res=True)
_simple(0xFF, "", 0x00, 0xA0, 0x20, 0x80, 0xC0)
_simple(0xFF, "", 0x18, jump=True)
_simple(0x3F, "wb", 0x07, 0x29)
_simple(0x3F, "bw", 0x09, 0x0E, 0x36)
_simple(0x3F, "ww", 0x0B, 0x15, 0x34, res=True)
_simple(0x3F, "bb", 0x35, 0x3D, res=True)
_simple(0x3F, "bb", 0x11, 0x2D)
_simple(0x3F, "wb", 0x0F, 0x2F, jump=True)
_simple(0x3F, "bb", 0x1F, jump=True)
_simple(0x1F, "bww", 0x01, 0x1E)
_simple(0x1F, "www", 0x05)


class Script:
    """b[p:end] walked: strings [(start, end)] without the closing 0, jumps
    [(where its word is, its target)]."""

    def __init__(self, b, p, end=None):
        self.b, self.p, self.end = b, p, len(b) if end is None else end
        self.strings, self.jumps = [], []
        while self.p < self.end:
            self.one()
        if self.p != self.end:
            raise DataError(f"a script runs past its end ({self.p} > {self.end})")

    def u8(self):
        self.p += 1
        return self.b[self.p - 1]

    def u16(self):
        self.p += 2
        return struct.unpack_from("<H", self.b, self.p - 2)[0]

    def var(self):
        if self.u16() & 0x2000:
            self.u16()

    def args(self, op, kinds):
        bits = 0x80
        for k in kinds:
            if k == "s":
                self.string()
                continue
            if k == "r":
                self.var()
                continue
            if op & bits:
                self.var()
            else:
                self.p += 2 if k == W else 1
            bits >>= 1

    def many(self):
        while True:
            op = self.u8()
            if op == 0xFF:
                return
            self.args(op, W)

    def string(self):
        start = self.p
        while True:
            c = self.u8()
            if c == 0:
                self.strings.append((start, self.p - 1))
                return
            if c == 0xFF and self.u8() not in (1, 2, 3, 8):
                self.p += 2

    def jump(self):
        at = self.p
        off = self.u16()
        self.jumps.append((at, (self.p + off) & 0xFFFF))

    def table(self, sub, table, what):
        kinds = table.get(sub) if isinstance(table, dict) else table[sub] if sub < len(table) else None
        if kinds is None:
            raise DataError(f"{what} {sub} at {self.p:#x}")
        return kinds

    def one(self):
        at = self.p
        op = self.u8()
        low, five, six = op & 0x7F, op & 0x1F, op & 0x3F
        for mask in (0xFF, 0x7F, 0x3F, 0x1F):
            if (mask, op & mask) in SIMPLE:
                kinds, res, jump = SIMPLE[mask, op & mask]
                if res:
                    self.var()
                self.args(op, kinds)
                if jump:
                    self.jump()
                return
        if low == 0x14 or op == 0xD8:
            if low == 0x14:
                self.args(op, B)
            while True:
                s = self.u8()
                if s == 0xFF:
                    return
                self.args(s, self.table(s & 31, PRINT, "print"))
                if s & 31 == 15:
                    return
        elif five == 0x0A:
            self.args(op, B)
            self.many()
        elif low == 0x0C:
            s = self.u8()
            self.args(s, "" if s & 0x3F == 17 else "bw" if s & 0x3F == 20 else B)
        elif six == 0x0D:
            self.args(op, "bb")
            self.p += 1
        elif six == 0x13:
            self.args(op, B)
            v3 = [1, 0, 0, 2, 0, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 20]
            kinds = {0: "b", 1: "b", 2: "bb", 3: "b", 4: "b", 5: "bb", 6: "b", 7: "bbb", 8: "",
                     9: "w", 10: "", 11: "bb", 12: "b", 13: "s", 14: "b", 16: "b", 17: "b", 20: ""}
            while True:
                s = self.u8()
                if s == 0xFF:
                    return
                n = (s & 31) - 1
                if n >= len(v3) or v3[n] not in kinds:
                    raise DataError(f"actor {n + 1} at {at:#x}")
                self.args(s, kinds[v3[n]])
        elif five == 0x19:
            if op & 0x80 or self.b[self.p] != 254:
                self.args(op, "bww")
            else:
                self.p += 1
        elif low == 0x1D:
            self.args(op, W)
            self.many()
            self.jump()
        elif six == 0x24:
            self.args(op, "wb")
            self.p += 4
        elif low == 0x26:
            self.var()
            n = self.u8()
            self.p += 2 * n if op & 0x80 else n
        elif op == 0x27:
            s = self.u8()
            self.args(s, self.table(s & 31, STRING, "string"))
        elif op == 0x2C:
            s = self.u8()
            if s & 31 == 14:
                self.many()
            else:
                self.args(s, CURSOR.get(s & 31, ""))
        elif op == 0x2E:
            self.p += 3
        elif low == 0x30:
            s = self.u8()
            self.args(s, "" if s & 31 == 4 else "bb")
        elif six == 0x33:
            s = self.u8()
            if s & 31 == 7:
                self.args(s, "bb")
                self.args(self.u8(), "bb")
                self.args(self.u8(), B)
            else:
                self.args(s, self.table(s & 31, ROOM, "room"))
        elif six == 0x37:
            self.args(op, "wb")
            self.many()
        elif six == 0x3F:
            self.args(op, "ww")
            self.args(self.u8(), "wwb")
        elif op in (0x40, 0x4C):
            self.many()
        elif low == 0x42:
            self.args(op, B)
            self.many()
        elif low == 0x54:
            self.args(op, "ws")
        elif op == 0x58:
            if self.u8():
                self.u8()
                self.jump()
        elif low == 0x5C:
            s = self.u8()
            self.args(s, W if s & 31 == 3 else "")
        elif low == 0x5D:
            self.args(op, W)
            self.many()
        elif low == 0x70:
            self.args(op, B)
            self.p += 2
        elif low == 0x7A:
            self.args(op, B)
            while True:
                s = self.u8()
                if s == 0xFF:
                    return
                self.args(s, self.table(s & 31, VERB, "verb"))
        elif op == 0x98:
            self.p += 1
        elif op == 0xA7:
            self.u8()
            while True:
                s = self.u8()
                k = s & 31
                if k == 1:
                    self.var()
                    self.var()
                elif k == 2:
                    self.args(s, "bb")
                elif k == 3:
                    while self.u8():
                        pass
                elif k in (4, 31):
                    return
                else:
                    raise DataError(f"variables {k} at {at:#x}")
        elif op == 0xAB:
            s = self.u8()
            self.args(s, "bbb")
        elif op == 0xAC:
            self.var()
            while True:
                s = self.u8()
                if s == 0xFF:
                    return
                if s & 31 == 1:
                    self.args(s, W)
                elif s & 31 == 6:
                    self.one()
        elif op == 0xAE:
            s = self.u8()
            self.args(s, B if s & 31 == 1 else "")
        elif op == 0xCC:
            self.u8()
            while self.u8():
                pass
        else:
            raise DataError(f"opcode {op:#x} at {at:#x}")


def replace(b, p, new, name=None):
    """The block `b` (its u32 size first) with its script from `p` on having
    the strings `new` ({which: bytes}), its jumps and size to match. Returns it
    and a function from an old offset to the new one."""
    s = Script(b, p)
    out, moves, at = bytearray(), [], 0
    for i, (a, z) in enumerate(s.strings):
        if i in new and new[i] != b[a:z]:
            out += b[at:a] + new[i]
            at = z
            moves.append((z, len(out) - z))
    out += b[at:]

    def moved(old):
        by = 0
        for z, d in moves:
            if old >= z:
                by = d
        return old + by
    for where, target in s.jumps:
        w = moved(where)
        struct.pack_into("<H", out, w, (moved(target) - (w + 2)) & 0xFFFF)
    struct.pack_into("<I", out, 0, len(out))
    return bytes(out), moved
