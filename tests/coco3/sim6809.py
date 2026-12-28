# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""A small 6809 interpreter, just enough to run the v3 sound overlays' own code
under test (no hardware, no emulator): the usual opcodes, the GIME's slots 5
and 6 ($A000-$DFFF, 8K blocks), and calls to chosen addresses caught as hooks.
"""
import struct


class CPU:
    def __init__(self, hooks=None):
        self.m = bytearray(0x10000)
        self.blocks = {}                  # block number -> 8K bytearray
        self.slot = {5: 0, 6: 0}          # the MMU registers
        self.a = self.b = self.x = self.y = self.u = 0
        self.s = 0x7F00
        self.dp = 0
        self.cc = 0x50
        self.pc = 0
        self.hooks = hooks or {}
        self.io = None                    # f(addr, value) for writes to $FF50-$FF5F
        self.steps = 0

    # -- memory
    def blk(self, n):
        return self.blocks.setdefault(n, bytearray(0x2000))

    def rd(self, a):
        a &= 0xFFFF
        if 0xA000 <= a < 0xE000:
            s = 5 if a < 0xC000 else 6
            return self.blk(self.slot[s])[a & 0x1FFF]
        if a in (0xFFA5, 0xFFA6):
            return self.slot[a - 0xFFA0]
        return self.m[a]

    def wr(self, a, v):
        a &= 0xFFFF
        v &= 0xFF
        if 0xA000 <= a < 0xE000:
            s = 5 if a < 0xC000 else 6
            self.blk(self.slot[s])[a & 0x1FFF] = v
        elif a in (0xFFA5, 0xFFA6):
            self.slot[a - 0xFFA0] = v & 0x3F
        elif 0xFF50 <= a < 0xFF60 and self.io:
            self.io(a, v)
        else:
            self.m[a] = v

    def rd16(self, a):
        return (self.rd(a) << 8) | self.rd(a + 1)

    def wr16(self, a, v):
        self.wr(a, v >> 8)
        self.wr(a + 1, v)

    # -- registers
    @property
    def d(self):
        return (self.a << 8) | self.b

    @d.setter
    def d(self, v):
        self.a, self.b = (v >> 8) & 0xFF, v & 0xFF

    def f(self, bit):
        return (self.cc >> bit) & 1

    def sf(self, bit, v):
        self.cc = (self.cc & ~(1 << bit)) | ((1 if v else 0) << bit)

    C, V, Z, N, I, H, FF, E = 0, 1, 2, 3, 4, 5, 6, 7

    def nz8(self, r):
        self.sf(self.N, r & 0x80)
        self.sf(self.Z, (r & 0xFF) == 0)

    def nz16(self, r):
        self.sf(self.N, r & 0x8000)
        self.sf(self.Z, (r & 0xFFFF) == 0)

    def fetch(self):
        v = self.rd(self.pc)
        self.pc = (self.pc + 1) & 0xFFFF
        return v

    def fetch16(self):
        v = self.rd16(self.pc)
        self.pc = (self.pc + 2) & 0xFFFF
        return v

    def push(self, stack, v):
        r = getattr(self, stack) - 1
        setattr(self, stack, r & 0xFFFF)
        self.wr(r, v)

    def pull(self, stack):
        r = getattr(self, stack)
        v = self.rd(r)
        setattr(self, stack, (r + 1) & 0xFFFF)
        return v

    # -- addressing
    def ea_idx(self):
        pb = self.fetch()
        r = ("x", "y", "u", "s")[(pb >> 5) & 3]
        if not pb & 0x80:
            off = pb & 0x1F
            off -= 32 if off & 16 else 0
            return (getattr(self, r) + off) & 0xFFFF
        t = pb & 0x0F
        ind = pb & 0x10
        base = getattr(self, r)
        if t == 0:
            setattr(self, r, (base + 1) & 0xFFFF)
            ea = base
        elif t == 1:
            setattr(self, r, (base + 2) & 0xFFFF)
            ea = base
        elif t == 2:
            base = (base - 1) & 0xFFFF
            setattr(self, r, base)
            ea = base
        elif t == 3:
            base = (base - 2) & 0xFFFF
            setattr(self, r, base)
            ea = base
        elif t == 4:
            ea = base
        elif t == 5:
            ea = base + _s8(self.b)
        elif t == 6:
            ea = base + _s8(self.a)
        elif t == 8:
            ea = base + _s8(self.fetch())
        elif t == 9:
            ea = base + _s16(self.fetch16())
        elif t == 11:
            ea = base + _s16(self.d)
        elif t == 12:
            o = _s8(self.fetch())
            ea = self.pc + o
        elif t == 13:
            o = _s16(self.fetch16())
            ea = self.pc + o
        elif t == 15:
            ea = self.fetch16()
        else:
            raise NotImplementedError(f"indexed {pb:02X}")
        ea &= 0xFFFF
        if ind:
            ea = self.rd16(ea)
        return ea

    def ea(self, mode):
        if mode == "dir":
            return (self.dp << 8) | self.fetch()
        if mode == "ext":
            return self.fetch16()
        return self.ea_idx()

    # -- ALU
    def add8(self, a, b, c=0):
        r = a + b + c
        self.sf(self.H, ((a & 15) + (b & 15) + c) > 15)
        self.sf(self.C, r > 255)
        self.sf(self.V, (~(a ^ b) & (a ^ r)) & 0x80)
        r &= 0xFF
        self.nz8(r)
        return r

    def sub8(self, a, b, c=0):
        r = a - b - c
        self.sf(self.C, r < 0)
        self.sf(self.V, ((a ^ b) & (a ^ r)) & 0x80)
        r &= 0xFF
        self.nz8(r)
        return r

    def add16(self, a, b):
        r = a + b
        self.sf(self.C, r > 0xFFFF)
        self.sf(self.V, (~(a ^ b) & (a ^ r)) & 0x8000)
        r &= 0xFFFF
        self.nz16(r)
        return r

    def sub16(self, a, b):
        r = a - b
        self.sf(self.C, r < 0)
        self.sf(self.V, ((a ^ b) & (a ^ r)) & 0x8000)
        r &= 0xFFFF
        self.nz16(r)
        return r

    def ld8(self, v):
        self.nz8(v)
        self.sf(self.V, 0)
        return v

    def ld16(self, v):
        self.nz16(v)
        self.sf(self.V, 0)
        return v

    def unary(self, op, v):
        """op: neg com lsr ror asr asl rol dec inc tst clr on an 8-bit v."""
        if op == "neg":
            return self.sub8(0, v)
        if op == "com":
            r = (~v) & 0xFF
            self.nz8(r)
            self.sf(self.V, 0)
            self.sf(self.C, 1)
            return r
        if op == "lsr":
            self.sf(self.C, v & 1)
            r = v >> 1
            self.nz8(r)
            return r
        if op == "ror":
            c = self.f(self.C)
            self.sf(self.C, v & 1)
            r = (v >> 1) | (c << 7)
            self.nz8(r)
            return r
        if op == "asr":
            self.sf(self.C, v & 1)
            r = (v >> 1) | (v & 0x80)
            self.nz8(r)
            return r
        if op == "asl":
            self.sf(self.C, v & 0x80)
            r = (v << 1) & 0xFF
            self.sf(self.V, (v ^ r) & 0x80)
            self.nz8(r)
            return r
        if op == "rol":
            c = self.f(self.C)
            self.sf(self.C, v & 0x80)
            r = ((v << 1) | c) & 0xFF
            self.sf(self.V, (v ^ r) & 0x80)
            self.nz8(r)
            return r
        if op == "dec":
            r = (v - 1) & 0xFF
            self.sf(self.V, v == 0x80)
            self.nz8(r)
            return r
        if op == "inc":
            r = (v + 1) & 0xFF
            self.sf(self.V, v == 0x7F)
            self.nz8(r)
            return r
        if op == "tst":
            self.nz8(v)
            self.sf(self.V, 0)
            return v
        if op == "clr":
            self.cc = (self.cc & ~0x0F) | 0x04
            return 0
        raise NotImplementedError(op)

    def cond(self, c):
        C, Z, N, V = self.f(0), self.f(2), self.f(3), self.f(1)
        return [True, False, not (C or Z), bool(C or Z), not C, bool(C), not Z, bool(Z),
                not V, bool(V), not N, bool(N), not (N ^ V), bool(N ^ V),
                not (Z or (N ^ V)), bool(Z or (N ^ V))][c]

    def tfr_reg(self, n):
        return {0: self.d, 1: self.x, 2: self.y, 3: self.u, 4: self.s, 5: self.pc,
                8: self.a, 9: self.b, 10: self.cc, 11: self.dp}[n]

    def set_reg(self, n, v):
        if n == 0:
            self.d = v
        elif n == 1:
            self.x = v & 0xFFFF
        elif n == 2:
            self.y = v & 0xFFFF
        elif n == 3:
            self.u = v & 0xFFFF
        elif n == 4:
            self.s = v & 0xFFFF
        elif n == 5:
            self.pc = v & 0xFFFF
        elif n == 8:
            self.a = v & 0xFF
        elif n == 9:
            self.b = v & 0xFF
        elif n == 10:
            self.cc = v & 0xFF
        elif n == 11:
            self.dp = v & 0xFF

    def call(self, addr, ret=0xFFF0, limit=50_000_000):
        """JSR addr and run until it returns to `ret` (return stack)."""
        self.push("s", ret & 0xFF)
        self.push("s", ret >> 8)
        self.pc = addr
        while self.pc != ret:
            if self.pc in self.hooks:
                self.hooks[self.pc](self)
                self.pc = self.pull_ret()
                continue
            self.step()
            self.steps += 1
            if self.steps > limit:
                raise RuntimeError("runaway")

    def pull_ret(self):
        h = self.pull("s")
        return (h << 8) | self.pull("s")

    def step(self):
        op = self.fetch()
        if op == 0x10 or op == 0x11:
            return self.page(op)
        hi, lo = op >> 4, op & 15
        if hi == 0:                                    # direct unary
            u = {0: "neg", 3: "com", 4: "lsr", 6: "ror", 7: "asr", 8: "asl", 9: "rol",
                 10: "dec", 12: "inc", 13: "tst", 15: "clr"}
            if lo in u:
                ea = self.ea("dir")
                self.wr(ea, self.unary(u[lo], self.rd(ea)))
                return
            if lo == 14:
                self.pc = self.ea("dir")
                return
        if hi == 6 or hi == 7:                         # indexed / extended unary
            u = {0: "neg", 3: "com", 4: "lsr", 6: "ror", 7: "asr", 8: "asl", 9: "rol",
                 10: "dec", 12: "inc", 13: "tst", 15: "clr"}
            mode = "idx" if hi == 6 else "ext"
            if lo in u:
                ea = self.ea(mode)
                v = self.unary(u[lo], self.rd(ea)) if u[lo] != "clr" else self.unary("clr", 0)
                if u[lo] != "tst":
                    self.wr(ea, v)
                return
            if lo == 14:
                self.pc = self.ea(mode)
                return
        if hi == 1:
            if op == 0x12:
                return
            if op == 0x16:
                o = self.fetch16()
                self.pc = (self.pc + o) & 0xFFFF
                return
            if op == 0x17:
                o = self.fetch16()
                self.push("s", self.pc & 0xFF)
                self.push("s", self.pc >> 8)
                self.pc = (self.pc + o) & 0xFFFF
                return
            if op == 0x1A:
                self.cc |= self.fetch()
                return
            if op == 0x1C:
                self.cc &= self.fetch()
                return
            if op == 0x1D:
                self.d = _s8(self.b) & 0xFFFF
                self.nz16(self.d)
                return
            if op == 0x1E or op == 0x1F:
                pb = self.fetch()
                s, d = pb >> 4, pb & 15
                v = self.tfr_reg(s)
                if op == 0x1E:
                    w = self.tfr_reg(d)
                    self.set_reg(s, w)
                if (s < 8) != (d < 8):
                    raise NotImplementedError("mixed tfr")
                self.set_reg(d, v)
                return
        if hi == 2:                                    # short branches
            o = _s8(self.fetch())
            if self.cond(lo):
                self.pc = (self.pc + o) & 0xFFFF
            return
        if hi == 3:
            if lo <= 3:                                # leax leay leas leau
                ea = self.ea_idx()
                r = ("x", "y", "s", "u")[lo]
                setattr(self, r, ea)
                if lo < 2:
                    self.sf(self.Z, ea == 0)
                return
            if lo == 4 or lo == 6:                     # pshs pshu
                st = "s" if lo == 4 else "u"
                pb = self.fetch()
                if pb & 0x80:
                    self.push(st, self.pc & 0xFF)
                    self.push(st, self.pc >> 8)
                if pb & 0x40:
                    o = self.u if st == "s" else self.s
                    self.push(st, o & 0xFF)
                    self.push(st, o >> 8)
                if pb & 0x20:
                    self.push(st, self.y & 0xFF)
                    self.push(st, self.y >> 8)
                if pb & 0x10:
                    self.push(st, self.x & 0xFF)
                    self.push(st, self.x >> 8)
                if pb & 0x08:
                    self.push(st, self.dp)
                if pb & 0x04:
                    self.push(st, self.b)
                if pb & 0x02:
                    self.push(st, self.a)
                if pb & 0x01:
                    self.push(st, self.cc)
                return
            if lo == 5 or lo == 7:                     # puls pulu
                st = "s" if lo == 5 else "u"
                pb = self.fetch()
                if pb & 0x01:
                    self.cc = self.pull(st)
                if pb & 0x02:
                    self.a = self.pull(st)
                if pb & 0x04:
                    self.b = self.pull(st)
                if pb & 0x08:
                    self.dp = self.pull(st)
                if pb & 0x10:
                    h = self.pull(st)
                    self.x = (h << 8) | self.pull(st)
                if pb & 0x20:
                    h = self.pull(st)
                    self.y = (h << 8) | self.pull(st)
                if pb & 0x40:
                    h = self.pull(st)
                    v = (h << 8) | self.pull(st)
                    if st == "s":
                        self.u = v
                    else:
                        self.s = v
                if pb & 0x80:
                    h = self.pull(st)
                    self.pc = (h << 8) | self.pull(st)
                return
            if lo == 9:                                # rts
                self.pc = self.pull_ret()
                return
            if lo == 10:                               # abx
                self.x = (self.x + self.b) & 0xFFFF
                return
            if lo == 13:                               # mul
                r = self.a * self.b
                self.d = r
                self.sf(self.Z, r == 0)
                self.sf(self.C, r & 0x80)
                return
        if hi == 4 or hi == 5:                         # inherent 8-bit
            u = {0: "neg", 3: "com", 4: "lsr", 6: "ror", 7: "asr", 8: "asl", 9: "rol",
                 10: "dec", 12: "inc", 13: "tst", 15: "clr"}
            if lo in u:
                if hi == 4:
                    self.a = self.unary(u[lo], self.a)
                else:
                    self.b = self.unary(u[lo], self.b)
                return
        if hi >= 8:
            return self.alu(op)
        raise NotImplementedError(f"opcode {op:02X} at {self.pc - 1:04X}")

    def operand8(self, mode):
        if mode == "imm":
            return self.fetch()
        return self.rd(self.ea(mode))

    def alu(self, op):
        hi, lo = op >> 4, op & 15
        mode = {8: "imm", 0xC: "imm", 9: "dir", 0xD: "dir", 0xA: "idx", 0xE: "idx",
                0xB: "ext", 0xF: "ext"}[hi]
        cb = hi >= 0xC                                 # the B / D / U half
        acc = "b" if cb else "a"
        if lo == 0xD:
            if op == 0x8D:                             # bsr
                o = _s8(self.fetch())
                self.push("s", self.pc & 0xFF)
                self.push("s", self.pc >> 8)
                self.pc = (self.pc + o) & 0xFFFF
            elif not cb:                               # jsr
                ea = self.ea(mode)
                self.push("s", self.pc & 0xFF)
                self.push("s", self.pc >> 8)
                self.pc = ea
            else:                                      # std
                ea = self.ea(mode)
                self.wr16(ea, self.d)
                self.ld16(self.d)
            return
        if lo == 3:
            v = self.operand16(mode)
            self.d = self.add16(self.d, v) if cb else self.sub16(self.d, v)
            return
        if lo == 0xC:
            v = self.operand16(mode)
            if cb:
                self.d = self.ld16(v)
            else:
                self.sub16(self.x, v)
            return
        if lo == 0xE:
            v = self.operand16(mode)
            if cb:
                self.u = self.ld16(v)
            else:
                self.x = self.ld16(v)
            return
        if lo == 0xF:
            ea = self.ea(mode)
            r = self.u if cb else self.x
            self.wr16(ea, r)
            self.ld16(r)
            return
        r8 = getattr(self, acc)
        if lo == 7:
            ea = self.ea(mode)
            self.wr(ea, r8)
            self.ld8(r8)
            return
        v = self.operand8(mode)
        if lo == 0:
            setattr(self, acc, self.sub8(r8, v))
        elif lo == 1:
            self.sub8(r8, v)
        elif lo == 2:
            setattr(self, acc, self.sub8(r8, v, self.f(0)))
        elif lo == 4:
            setattr(self, acc, self.ld8(r8 & v))
        elif lo == 5:
            self.ld8(r8 & v)
        elif lo == 6:
            setattr(self, acc, self.ld8(v))
        elif lo == 8:
            setattr(self, acc, self.ld8(r8 ^ v))
        elif lo == 9:
            setattr(self, acc, self.add8(r8, v, self.f(0)))
        elif lo == 0xA:
            setattr(self, acc, self.ld8(r8 | v))
        else:
            setattr(self, acc, self.add8(r8, v))

    def operand16(self, mode):
        if mode == "imm":
            return self.fetch16()
        return self.rd16(self.ea(mode))

    def page(self, p):
        op = self.fetch()
        if p == 0x10 and (op >> 4) == 2:               # long branches
            o = self.fetch16()
            if self.cond(op & 15):
                self.pc = (self.pc + o) & 0xFFFF
            return
        if p == 0x10 and op in (0x83, 0x93, 0xA3, 0xB3):          # cmpd
            mode = {0x83: "imm", 0x93: "dir", 0xA3: "idx", 0xB3: "ext"}[op]
            self.sub16(self.d, self.operand16(mode))
            return
        if p == 0x10 and op in (0x8C, 0x9C, 0xAC, 0xBC):          # cmpy
            mode = {0x8C: "imm", 0x9C: "dir", 0xAC: "idx", 0xBC: "ext"}[op]
            self.sub16(self.y, self.operand16(mode))
            return
        if p == 0x10 and op in (0x8E, 0x9E, 0xAE, 0xBE):          # ldy
            mode = {0x8E: "imm", 0x9E: "dir", 0xAE: "idx", 0xBE: "ext"}[op]
            self.y = self.ld16(self.operand16(mode))
            return
        if p == 0x10 and op in (0x9F, 0xAF, 0xBF):                # sty
            mode = {0x9F: "dir", 0xAF: "idx", 0xBF: "ext"}[op]
            ea = self.ea(mode)
            self.wr16(ea, self.y)
            self.ld16(self.y)
            return
        if p == 0x11 and op in (0x83, 0x93, 0xA3, 0xB3):          # cmpu
            mode = {0x83: "imm", 0x93: "dir", 0xA3: "idx", 0xB3: "ext"}[op]
            self.sub16(self.u, self.operand16(mode))
            return
        if p == 0x10 and op in (0xCE, 0xFE):       # LDS
            self.s = self.fetch16() if op == 0xCE else self.rd16(self.fetch16())
            self.ld16(self.s)
            return
        if p == 0x10 and op == 0xFF:               # STS
            self.wr16(self.fetch16(), self.s)
            self.ld16(self.s)
            return
        raise NotImplementedError(f"opcode {p:02X}{op:02X} at {self.pc - 2:04X}")


def _s8(v):
    return v - 256 if v & 0x80 else v


def _s16(v):
    return v - 65536 if v & 0x8000 else v
