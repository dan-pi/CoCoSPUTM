#!/usr/bin/env python3
# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""CoCoSPUTM - translate the C64 version's 6502 sound driver to 6809 code

The C64 releases of Maniac Mansion play their sound with a 6502 driver in
the engine (MM1, $4733-$54C4) and a code resource (sound 1) for the music
(tools/coco3/C64_SID_DRIVER.md). This reads both from the player's own
disks and writes a 6809 assembly file that does the same, instruction for
instruction, for the xSID at XSID_BASE: the same SID writes on the same
ticks. It is generated at build time; the driver itself is not in the
repository.

  python3 sid6502.py DISK1.d64 DISK2.d64 OUT.asm    (SID writes: XSID_BASE+n)
  python3 sid6502.py ZAK2A.d64 ZAK2B.d64 OUT.asm --engine-disk ZAK1A.d64
  python3 sid6502.py --stub OUT.asm          (no C64 disks: a silent driver)

How the 6502 maps onto the 6809:

* A is A. X and Y live in memory as 16-bit words (high byte 0), so `LDX
  sd_rx` gives an index for `table,X`. B is scratch.
* Every flag the 6502 code reads is right when it reads it: a liveness pass
  finds which flags are read later; an instruction whose 6809 version
  changes a live flag the 6502 one would have left alone (stores,
  transfers, LDX for indexing, V by almost anything) is wrapped so the old
  flag comes back. N and Z after a store or transfer are already right when
  they came from the same register.
* The 6502 carry after CMP/SBC is the 6809's inverted (borrow). Each point
  in the code knows which sense the 6809 carry is in; BCC/BCS swap, and the
  carry is turned back only where the other sense is needed (ADC, ROR, a
  label where it is read, a call or return).
* The driver's variables and tables (and the music resource, which mixes
  code with frequency tables) are copied into the file as data; absolute
  addresses become labels in that copy. The zero-page pointers used with
  (zp),Y are kept high byte first. The resource tables ($78E7/$792D, the
  lock counts $7973) are the file's own tables, filled at init: the C64
  sounds' blob mapped at $8000-$DFFF (slots 4-6) while the driver runs.
* The relocation ($4C76) is done here: the vector table holds the
  translated routines, the trampoline ($53CA) is an indirect jump, the
  patched call at $48D4 calls handleMusicBuffer directly.

Entry points (all with the SID's slot picked and the blob mapped by the
caller, src/platform/coco3/sid_glue.asm): sd_tick, sd_reset_sid,
sd_reset_player, sd_init_sound (A = id), sd_stop_sound (A = id),
sd_stop_music, sd_init_music (A = id); sd_setup fills the tables.
"""

import argparse
import re
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

N, Z, V, C = "N", "Z", "V", "C"
ALL = frozenset("NZVC")
CCBIT = {N: 0x08, Z: 0x04, V: 0x02, C: 0x01}

# ---- 6502 decoding ---------------------------------------------------------

MODE_LEN = {"imp": 1, "acc": 1, "imm": 2, "zpg": 2, "zpx": 2, "zpy": 2, "abs": 3, "abx": 3,
            "aby": 3, "ind": 3, "inx": 2, "iny": 2, "rel": 2}


def opcode_table():
    from py65.devices.mpu6502 import MPU
    return MPU().disassemble


class Ins:
    def __init__(self, addr, op, mnem, mode, arg):
        self.addr, self.op, self.mnem, self.mode, self.arg = addr, op, mnem, mode, arg
        self.len = MODE_LEN[mode]

    def __repr__(self):
        return f"${self.addr:04X} {self.mnem} {self.mode} {self.arg if self.arg is not None else ''}"


# flags each 6502 instruction reads / sets
USES = {"ADC": {C}, "SBC": {C}, "ROL": {C}, "ROR": {C}, "BCC": {C}, "BCS": {C}, "BEQ": {Z},
        "BNE": {Z}, "BMI": {N}, "BPL": {N}, "BVC": {V}, "BVS": {V}, "PHP": set(ALL)}
DEFS = {"ADC": ALL, "SBC": ALL, "AND": {N, Z}, "ORA": {N, Z}, "EOR": {N, Z}, "ASL": {N, Z, C},
        "LSR": {N, Z, C}, "ROL": {N, Z, C}, "ROR": {N, Z, C}, "BIT": {N, Z, V}, "CMP": {N, Z, C},
        "CPX": {N, Z, C}, "CPY": {N, Z, C}, "DEC": {N, Z}, "INC": {N, Z}, "DEX": {N, Z},
        "DEY": {N, Z}, "INX": {N, Z}, "INY": {N, Z}, "LDA": {N, Z}, "LDX": {N, Z}, "LDY": {N, Z},
        "TAX": {N, Z}, "TAY": {N, Z}, "TXA": {N, Z}, "TYA": {N, Z}, "PLA": {N, Z}, "PLP": ALL,
        "CLC": {C}, "SEC": {C}, "CLV": {V}}


# ---- the game's layout -----------------------------------------------------

class Layout:
    """What differs between the games' drivers. api: the calls the glue
    makes (sid_glue.asm), as 6809 lines; {D:addr} is a 6502 data address,
    {L:addr} a 6502 routine."""
    vectors = []
    code_vectors = 0
    vec_lo = vec_hi = None
    trampoline = None
    patched_jsr = {}
    reloc_mark = None
    stubs = set()
    res_entries = {}
    smc = {}                         # instruction -> pointer: its operand is stored to
    code_res = (1,)
    entries = {}


class MMLayout(Layout):
    """Maniac Mansion: MM1 at $0400, the code resource disassembled at R."""
    name = "Maniac Mansion"
    engine_file = "MM1"
    R = 0x7DE2                       # (any address: where the resource is decoded)
    core = (0x4700, 0x5500)          # the driver: code, variables, tables
    roots = [0x481B, 0x48D8, 0x48F7, 0x4D0A, 0x5093, 0x4CAA]
    res_entries = {"init_music": 0x0004}
    stubs = {0x4C76}                  # relocation: done here
    vectors = [0x00CC, 0x014D, 0x03B9, 0x044B, 0x03F4, 0x014F, 0x04D2, 0x04FD, 0x055E]
    code_vectors = 7                 # vectors 0-6 are routines, 7-8 tables
    vec_lo, vec_hi = 0x5490, 0x5499
    trampoline = 0x53CA              # JMP $xxxx, operand stored first
    patched_jsr = {0x48D4: 0x014D}   # JSR (patched to resource + $14D)
    reloc_mark = (0x547C, 0x547D)    # the address relocated for (lo, hi)
    zp_pairs = [(0xBA, 0xBB), (0xBC, 0xBD), (0xBF, 0xC0), (0xC1, 0xC2), (0xD4, 0xD5), (0xD6, 0xD7)]
    externals = {0xFE71: "sd_fe71", 0xFEA1: "sd_fea1", 0xFEA2: "sd_fea2", 0xFEA3: "sd_fea3"}
    tables = (0x78E7, 0x792D, 0x7973)   # resource address high, low; lock count
    n_sounds = 70
    code_res = (1, 2)
    chan_buffers = [0x53CD, 0x53FA, 0x5427]
    # how the engine calls it: $65EA music, $664D effects, the IRQ's $1836
    api = {
        "init": ["LDA #1", "STA sd_fea3",                 # the music code's id
                 "LDA sd_res_hi+1", "STA sd_fea1", "LDA sd_res_lo+1", "STA sd_fea2",
                 "LDX #XSID_BASE", "LDA #8", "STA 4,X", "STA 11,X", "STA 18,X",
                 "CLR 4,X", "CLR 11,X", "CLR 18,X",       # (the generators synchronised)
                 "JMP {L:48D8}"],                         # resetSID
        "start": ["PSHS A", "LDX #sd_res_hi", "LDB A,X", "LDX #sd_res_lo", "LDA A,X",
                  "EXG A,B", "TFR D,X", "LDA 4,X", "CMPA #7", "BNE @fx",
                  "LDA #1", "STA sd_fea3", "LDA sd_res_hi+1", "STA sd_fea1",
                  "LDA sd_res_lo+1", "STA sd_fea2", "PULS A", "JMP {L:init_music}",
                  "@fx LDA ,S", "JSR {L:5093}", "PULS A", "JSR {L:4D0A}",
                  "LDA #1", "STA sd_fe71", "RTS"],
        "stop": ["JMP {L:5093}"],
        "stop_music": ["JMP {L:4CAA}"],
        "stop_all": ["JMP {L:48F7}"],
        "tick": ["LDX #sd_res_hi", "LDB sd_fea3", "LDA B,X", "STA sd_fea1",
                 "LDX #sd_res_lo", "LDA B,X", "STA sd_fea2", "JMP {L:481B}"],
        # the song playing, or the id queued or on one of the first 4 channels
        "playing": ["CMPA {D:546D}", "BNE @ch", "TST {D:4816}", "BNE @yes",
                    "@ch LDB #3", "@lp LDX #{D:4772}", "CMPA B,X", "BEQ @yes",
                    "LDX #{D:479C}", "CMPA B,X", "BEQ @yes", "DECB", "BPL @lp",
                    "CLRB", "RTS", "@yes LDB #1", "RTS"],
        "music_on": ["CLRB", "TST {D:4816}", "BEQ @no", "INCB", "@no RTS"],
    }


class ZakLayout(Layout):
    """Zak McKracken: AA at $0400; the music code resource is built for a
    fixed address, $C300 (its length word), so R is where it really is."""
    name = "Zak McKracken"
    engine_file = "AA"
    R = 0xC300
    core = (0x3C80, 0x4600)
    roots = [0x3FE0, 0x4081, 0x3E52, 0x3FCE, 0x4332]
    res_entries = {"start_music": 0x0004}
    zp_pairs = [(0xA7, 0xA8), (0xA9, 0xAA), (0xAC, 0xAD), (0xAE, 0xAF)]
    smc = {0x3D93: "sd_smc0"}         # LDA $FFFF,Y with the sound's address stored in
    externals = {0xFC31: "sd_fc31", 0xFC32: "sd_fc32", 0xFE7F: "sd_fe7f"}
    tables = (0x7441, 0x74C0, 0x753F)
    n_sounds = 127
    chan_buffers = [0x4406, 0x4433, 0x4460]
    # the engine: $57BC startSound (stop, queue; $FC31 bit 7 meanwhile),
    # $57A5 startMusic ($C304); $FC32 set by its main loop each frame
    api = {
        "init": ["JMP {L:4081}"],
        "start": ["PSHS A", "LDX #sd_res_hi", "LDB A,X", "LDX #sd_res_lo", "LDA A,X",
                  "EXG A,B", "TFR D,X", "LDA 4,X", "CMPA #7", "BNE @fx",
                  "PULS A", "JMP {L:start_music}",
                  "@fx LDA sd_fc31", "ORA #$80", "STA sd_fc31",
                  "LDA ,S", "JSR {L:3E52}", "PULS A", "JSR {L:3FCE}",
                  "LDA sd_fc31", "ANDA #$7F", "STA sd_fc31", "LDA #1", "STA sd_fc32", "RTS"],
        "stop": ["JMP {L:3E52}"],
        "stop_music": ["JMP {L:4332}"],
        "stop_all": ["JMP {L:4081}"],
        "tick": ["JMP {L:3FE0}"],
        # a sound playing or queued holds a lock on it (bit 7: the engine's)
        "playing": ["LDX #sd_res_lock", "LDB A,X", "ANDB #$7F", "BEQ @no", "LDB #1",
                    "@no RTS"],
        "music_on": ["CLRB", "TST {D:43E8}", "BEQ @no", "INCB", "@no RTS"],
    }


LAYOUTS = {"mm": MMLayout, "zak": ZakLayout}


# ---- the translator ----------------------------------------------------------

class Translator:
    smc_addrs = set()
    def __init__(self, core_img, res_img, lay):
        self.core_img = core_img     # 64K bytearray: the engine at its address
        self.res = res_img           # the code resource, its length word first
        self.lay = lay
        Translator.smc_addrs = set(lay.smc)
        self.ops = opcode_table()
        self.ins = {}
        self.labels = set()          # addresses needing a label (branch/jump/call targets)
        self.calls_after = set()     # instruction addresses following a JSR
        self.out = []
        self.uniq = 0
        self.xreg = None             # the 6809's X holds sd_rx ("rx"), sd_ry ("ry")

    # -- memory --
    def in_res(self, a):
        return self.lay.R <= a < self.lay.R + len(self.res)

    def byte(self, a):
        if self.in_res(a):
            return self.res[a - self.lay.R]
        return self.core_img[a]

    def lab(self, a):
        if self.in_res(a):
            return f"Q{a - self.lay.R:04X}"
        return f"L{a:04X}"

    # -- walk --
    def decode(self, a):
        op = self.byte(a)
        mnem, mode = self.ops[op]
        if mnem == "???" or mnem == "BRK":
            raise SystemExit(f"${a:04X}: ran into data (${op:02X})")
        n = MODE_LEN[mode]
        arg = None
        if n == 2:
            arg = self.byte(a + 1)
            if mode == "rel":
                arg = (a + 2 + (arg - 256 if arg & 0x80 else arg)) & 0xFFFF
        elif n == 3:
            arg = self.byte(a + 1) | self.byte(a + 2) << 8
        return Ins(a, op, mnem, mode, arg)

    def walk(self):
        lay = self.lay
        roots = list(lay.roots) + [lay.R + o for o in lay.res_entries.values()]
        roots += [lay.R + o for o in lay.vectors[:lay.code_vectors]]
        roots += [lay.R + o for o in lay.patched_jsr.values()]
        self.roots = set(roots)
        todo = list(roots)
        while todo:
            a = todo.pop()
            self.labels.add(a)
            while a not in self.ins:
                if a in lay.stubs:
                    self.ins[a] = None
                    break
                i = self.decode(a)
                if i.mnem == "JSR" and a in lay.patched_jsr:
                    i.arg = lay.R + lay.patched_jsr[a]
                if i.mnem in ("BCC", "BCS"):
                    j = self.decode(a + 2)
                    if j.mnem == ("BCS" if i.mnem == "BCC" else "BCC") and j.arg == i.arg:
                        i.mnem = "BRA"       # BCC x / BCS x: always taken
                self.ins[a] = i
                if i.mnem == "JMP" and i.mode == "ind":
                    raise SystemExit(f"${a:04X}: JMP (ind)")
                if i.mode == "rel" or i.mnem in ("JSR", "JMP"):
                    t = i.arg
                    if i.mnem in ("JSR", "JMP") and t == lay.trampoline:
                        pass
                    else:
                        if not (self.in_res(t) or lay.core[0] <= t < lay.core[1]):
                            raise SystemExit(f"${a:04X}: {i.mnem} outside the driver ${t:04X}")
                        self.labels.add(t)
                        todo.append(t)
                if i.mnem == "JSR":
                    self.calls_after.add(a + 3)
                    self.labels.add(a + 3)
                if i.mnem in ("RTS", "RTI", "JMP", "BRA"):
                    break
                a += i.len
                if a in self.ins:
                    self.labels.add(a)

    def succ(self, i):
        """Successors in this routine (JSR: the next instruction)."""
        if i.mnem in ("RTS", "RTI"):
            return []
        if i.mnem == "JMP":
            return [] if i.arg == self.lay.trampoline else [i.arg]
        if i.mnem == "BRA":
            return [i.arg]
        if i.mode == "rel":
            return [i.arg, i.addr + 2]
        return [i.addr + i.len]

    # -- liveness of the four flags --
    def liveness(self):
        lay = self.lay
        # each routine (a call target or an entry): its instructions, and the
        # points its callers return to
        returns_to = {}
        for a, i in self.ins.items():
            if i is not None and i.mnem == "JSR":
                ts = ([lay.R + o for o in lay.vectors[:lay.code_vectors]]
                      if i.arg == lay.trampoline else [i.arg])
                for t in ts:
                    returns_to.setdefault(t, set()).add(a + 3)
        for r in self.roots:
            returns_to.setdefault(r, set())
        rts_of = {}                  # RTS address -> the return points
        for r, rets in returns_to.items():
            seen, todo = set(), [r]
            while todo:
                b = todo.pop()
                if b in seen or b not in self.ins:
                    continue
                seen.add(b)
                i = self.ins[b]
                if i is None or i.mnem in ("RTS", "RTI"):
                    rts_of.setdefault(b, set()).update(rets)
                    continue
                if i.mnem == "JMP" and i.arg == lay.trampoline:
                    continue         # (a tail call: the vector's RTS returns)
                todo.extend(self.succ(i))
        self.rts_of = rts_of
        live_in = {a: set() for a in self.ins}
        changed = True
        while changed:
            changed = False
            for a in sorted(self.ins, reverse=True):
                i = self.ins[a]
                if i is None or i.mnem in ("RTS", "RTI"):
                    lin = set()
                    for p in rts_of.get(a, ()):
                        lin |= live_in.get(p, set())
                else:
                    out = self.live_out(i, live_in)
                    use = set(USES.get(i.mnem, ()))
                    if i.mnem == "PHP":            # what's read after its PLP
                        use = set(live_in.get(self.plp_after(i.addr), set()))
                    if i.mnem == "JSR":
                        if i.arg == lay.trampoline:
                            callee = set()
                            for o in lay.vectors[:lay.code_vectors]:
                                callee |= live_in.get(lay.R + o, set())
                        else:
                            callee = live_in.get(i.arg, set())
                        lin = callee | use
                    else:
                        defs = set(DEFS.get(i.mnem, ()))
                        lin = (out - defs) | use
                if lin != live_in[a]:
                    live_in[a] = lin
                    changed = True
        self.live_in = live_in

    @staticmethod
    def xreg_after(i, s):
        """What the 6809's X holds after i (the operand's LDX, then what
        the instruction changes); s before it."""
        if i is None:
            return None
        if i.addr in Translator.smc_addrs:
            s = None
        elif i.mode in ("abx", "zpx"):
            s = "rx"
        elif i.mode in ("aby", "zpy"):
            s = "ry"
        elif i.mode == "iny":
            s = None
        if i.mnem in ("LDX", "INX", "DEX", "TAX") and s == "rx":
            s = None
        if i.mnem in ("LDY", "INY", "DEY", "TAY") and s == "ry":
            s = None
        if i.mnem in ("JSR", "RTS", "RTI", "PLP"):
            s = None
        return s

    def xreg_flow(self):
        """At each label, what the 6809's X holds whichever way it's
        reached (None: not known), so a loop keeps its index loaded."""
        TOP = "top"
        st = {a: TOP for a in self.ins}
        for r in self.roots | self.calls_after:
            st[r] = None
        changed = True
        while changed:
            changed = False
            for a in sorted(self.ins):
                i = self.ins[a]
                if i is None or st[a] == TOP:
                    continue
                out = self.xreg_after(i, st[a])
                succ = [] if i.mnem in ("RTS", "RTI") else self.succ(i)
                if i.mnem == "JSR":
                    succ = []        # (its return point is None)
                for t in succ:
                    if t not in st:
                        continue
                    new = out if st[t] == TOP else (st[t] if st[t] == out else None)
                    if t in self.roots or t in self.calls_after:
                        new = None
                    if new != st[t]:
                        st[t] = new
                        changed = True
        self.xreg_in = {a: (None if v == TOP else v) for a, v in st.items()}

    def plp_after(self, a):
        """The instruction after the PLP matching the PHP at a."""
        for b in range(a + 1, a + 48):
            j = self.ins.get(b)
            if j is not None and j.mnem == "PLP":
                return b + 1
        raise SystemExit(f"${a:04X}: PHP without a PLP")

    def live_out(self, i, live_in=None):
        live_in = live_in if live_in is not None else self.live_in
        if i.mnem in ("RTS", "RTI"):
            return set(live_in.get(i.addr, set()))
        s = set()
        for t in self.succ(i):
            s |= live_in.get(t, set())
        return s

    # -- operands --
    def zp(self, a):
        for k, (lo, hi) in enumerate(self.lay.zp_pairs):
            if a == lo:
                return f"sd_zp+{2 * k + 1}"
            if a == hi:
                return f"sd_zp+{2 * k}"
        raise SystemExit(f"zero page ${a:02X} not mapped")

    def data(self, a):
        """The 6809 expression for 6502 data address a (a base for indexing)."""
        lay = self.lay
        for at, name in lay.smc.items():
            if a == at + 1:
                return f"{name}+1"
            if a == at + 2:
                return name
        if lay.trampoline is not None and a == lay.trampoline + 1:
            return "sd_tramp+1"
        if lay.trampoline is not None and a == lay.trampoline + 2:
            return "sd_tramp"
        if a < 0x100:
            return self.zp(a)
        if self.in_res(a):
            return f"sd_r1+${a - lay.R:04X}"
        if lay.core[0] <= a < lay.core[1]:
            self.core_data.add(a)
            return f"sd_m+${a - lay.core[0]:04X}"
        if a in lay.externals:
            return lay.externals[a]
        for t, name in zip(lay.tables, ("sd_res_hi", "sd_res_lo", "sd_res_lock")):
            if t <= a < t + lay.n_sounds:
                return f"{name}+{a - t}"
        if 0xD400 <= a <= 0xD418:
            return f"XSID_BASE+{a - 0xD400}"
        raise SystemExit(f"data address ${a:04X} not mapped")

    def operand(self, i):
        """(prefix lines, 6809 operand) for a memory/immediate operand."""
        m = i.mode
        if m == "imm":
            return [], f"#${i.arg:02X}"
        if m in ("abs", "zpg"):
            return [], self.data(i.arg)
        if i.addr in self.lay.smc and m in ("abx", "aby"):
            # (an operand the code stores: a pointer, high byte first)
            self.xreg = None
            r = "rx" if m == "abx" else "ry"
            return [f"LDX {self.lay.smc[i.addr]}", f"LDB sd_{r}+1", "ABX"], ",X"
        if m in ("abx", "zpx", "aby", "zpy"):
            # (the 6809's X still holds the index from before: not reloaded)
            r = "rx" if m in ("abx", "zpx") else "ry"
            pre = [] if self.xreg == r else [f"LDX sd_{r}"]
            self.xreg = r
            return pre, f"{self.data(i.arg)},X"
        if m == "iny":
            p = self.zp((i.arg + 1) & 0xFF)          # (the pair, high byte first)
            self.xreg = None
            return [f"LDX {p}", "LDB sd_ry+1", "ABX"], ",X"
        raise SystemExit(f"{i}: addressing mode not handled")

    # -- emission --
    def new(self):
        self.uniq += 1
        return f"X{self.uniq}"

    def carry_to_normal(self):
        """6809 carry inverted -> the 6502's sense, N Z V kept."""
        a, b = self.new(), self.new()
        return [f"BCS {a}", "ORCC #$01", f"BRA {b}", f"{a} ANDCC #$FE", f"{b}"]

    def preserve(self, lines, keep):
        """Wrap lines so the flags in keep (6502 names) come back as before."""
        mask = sum(CCBIT[f] for f in keep)
        return (["PSHS CC"] + lines +
                ["PSHS CC", "PULS B", f"ANDB #${(~mask) & 0xFF:02X}", "PSHS B", "LDB 1,S",
                 f"ANDB #${mask:02X}", "ORB ,S+", "LEAS 1,S", "TFR B,CC"])

    def next_c_consumer(self, a):
        """The next instruction (straight line, no label crossed) that reads
        or sets C."""
        i = self.ins[a]
        a += i.len
        while a in self.ins and self.ins[a] is not None and a not in self.labels:
            j = self.ins[a]
            if C in USES.get(j.mnem, ()) or C in DEFS.get(j.mnem, ()) or j.mnem in ("JSR", "JMP", "RTS"):
                return j
            a += j.len
        return None

    def translate(self):
        lay = self.lay
        self.core_data = set()
        out = self.out
        inv = False                  # the 6809 carry is the 6502's inverted
        nzsrc = set()                # registers whose value N and Z reflect
        prev_flow = True             # the previous instruction falls through
        for a in sorted(self.ins):
            i = self.ins[a]
            if a in self.labels or not prev_flow:
                self.xreg = self.xreg_in.get(a)   # (what the 6809's X holds)
            if a in self.labels:
                if prev_flow and inv and C in self.live_in[a]:
                    out.extend("        " + x if not x.startswith("X") else x for x in self.carry_to_normal())
                inv = False
                nzsrc = set()
                out.append(f"{self.lab(a)}")
            elif not prev_flow:
                inv, nzsrc = False, set()
            if i is None:            # a stub
                out.append("        RTS")
                prev_flow = False
                continue
            if "Zak" in self.lay.name and a == 0x3F2E:
                # If channel A is still occupied when allocated, stop it first
                # so sd_res_lock and the free-voice count stay balanced.
                lbl = self.new()
                out.extend([
                    "        PSHS A",
                    "        LDB sd_rx+1",
                    "        PSHS B",
                    "        STA sd_rx+1",
                    "        LDX sd_rx",
                    "        TST sd_m+$06F5,X",
                    f"        BEQ {lbl}",
                    "        JSR L3E98",
                    f"{lbl}    PULS B",
                    "        STB sd_rx+1",
                    "        PULS A",
                ])
            live = self.live_out(i)
            before = self.xreg
            lines, inv, nzsrc, ok = self.emit(i, inv, nzsrc, live)
            self.xreg = self.xreg_after(i, before)
            out.append(f"* {i!r}")
            out.extend(("        " + x) if not x.startswith("X") else x for x in lines)
            prev_flow = i.mnem not in ("RTS", "RTI", "JMP", "BRA")
        self.optimize_zak_sid_copy()
        self.optimize_mm_state_swaps()
        self.optimize_mm_step_table()


    def emit(self, i, inv, nzsrc, live):
        """6809 lines for one 6502 instruction. Returns (lines, inverted carry
        after, N/Z source registers after, -)."""
        lay = self.lay
        m = i.mnem
        defs = set(DEFS.get(m, ()))
        lines = []
        wrong = set()                # 6502 flags the lines leave wrong
        new_nz = nzsrc

        def need_normal():
            nonlocal inv
            if inv:
                lines.extend(self.carry_to_normal())
                inv = False

        def need_inverted():
            nonlocal inv
            if not inv:
                a, b = self.new(), self.new()
                lines.extend([f"BCS {a}", "ORCC #$01", f"BRA {b}", f"{a} ANDCC #$FE", f"{b}"])
                inv = True

        if m in ("LDA", "ADC", "SBC", "AND", "ORA", "EOR", "CMP"):
            pre, opnd = self.operand(i)
            if m == "ADC":
                need_normal()
            if m == "SBC":
                need_inverted()
            lines += pre
            lines.append({"LDA": "LDA", "ADC": "ADCA", "SBC": "SBCA", "AND": "ANDA",
                          "ORA": "ORA", "EOR": "EORA", "CMP": "CMPA"}[m] + " " + opnd)
            if m in ("SBC", "CMP"):
                inv = True
            elif m == "ADC":
                inv = False
            if m not in ("ADC", "SBC"):
                wrong |= {V}
            new_nz = {"A"} if m != "CMP" else set()
            if pre and m in ("ADC", "SBC"):
                pass
        elif m in ("LDX", "LDY"):
            r = "sd_rx" if m == "LDX" else "sd_ry"
            pre, opnd = self.operand(i)
            lines += pre + [f"LDB {opnd}", f"STB {r}+1"]
            wrong |= {V}
            new_nz = {m[2]}
        elif m in ("STA", "STX", "STY"):
            pre, opnd = self.operand(i)
            reg = m[2]
            if reg == "A":
                lines += pre + [f"STA {opnd}"]
            else:
                if i.mode == "iny":
                    raise SystemExit(f"{i}: B is in use")
                lines += [f"LDB sd_r{reg.lower()}+1"] + pre + [f"STB {opnd}"]
            # N, Z: now from the stored register
            if reg not in nzsrc:
                wrong |= {N, Z}
            wrong |= {V}
            # (wrong N/Z read later are put back below: the old source stands)
            new_nz = nzsrc if (reg in nzsrc or live & {N, Z}) else {reg}
        elif m in ("CPX", "CPY"):
            r = "sd_rx" if m == "CPX" else "sd_ry"
            pre, opnd = self.operand(i)
            if i.mode == "iny":
                raise SystemExit(f"{i}: B is in use")
            lines += [f"LDB {r}+1"] + pre + [f"CMPB {opnd}"]
            inv = True
            wrong |= {V}
            new_nz = set()
        elif m in ("TAX", "TAY"):
            lines.append(f"STA sd_r{m[2].lower()}+1")
            wrong |= {V}
            new_nz = {"A", m[2]}
        elif m in ("TXA", "TYA"):
            lines.append(f"LDA sd_r{m[1].lower()}+1")
            wrong |= {V}
            new_nz = {"A", m[1]}
        elif m in ("INX", "INY", "DEX", "DEY"):
            lines.append(("INC" if m[0] == "I" else "DEC") + f" sd_r{m[2].lower()}+1")
            wrong |= {V}
            new_nz = {m[2]}
        elif m in ("INC", "DEC"):
            pre, opnd = self.operand(i)
            lines += pre + [f"{m} {opnd}"]
            wrong |= {V}
            new_nz = set()
        elif m in ("ASL", "LSR", "ROL", "ROR"):
            if m in ("ROL", "ROR"):
                need_normal()
            if i.mode == "acc":
                lines.append(m + "A")
                new_nz = {"A"}
            else:
                pre, opnd = self.operand(i)
                lines += pre + [f"{m} {opnd}"]
                new_nz = set()
            inv = False
            if m in ("ASL", "ROL") or i.mode != "acc":
                wrong |= {V}         # (and the LDX of an indexed one)
        elif m == "BIT":
            opnd = self.data(i.arg)
            want = live & {N, V}
            if not want:
                lines.append(f"BITA {opnd}")
                wrong |= {N, V}
            elif want == {V} and not (live & {N, Z}):
                lines += [f"LDB {opnd}", "ANDB #$40", "ADDB #$40"]
                wrong |= {N, Z, C}
            else:
                # N = bit 7, V = bit 6, Z = (A AND m) = 0, C and the rest kept
                s = self.new()
                lines += ["PSHS CC", f"LDB {opnd}", "ANDB #$C0", "LSRB", "LSRB", "LSRB", "LSRB",
                          "BITB #$04", f"BEQ {s}a", "ORB #$02", f"{s}a ANDB #$0A", "PSHS B",
                          "TFR A,B", f"ANDB {opnd}", f"BNE {s}b", "LDB ,S", "ORB #$04",
                          "STB ,S", f"{s}b LDB 1,S", "ANDB #$F1", "ORB ,S+", "LEAS 1,S",
                          "TFR B,CC"]
            new_nz = set()
        elif m == "CLC" or m == "SEC":
            j = self.next_c_consumer(i.addr)
            want_inv = j is not None and j.mnem == "SBC"
            one = (m == "SEC") != want_inv           # the 6809 carry wanted
            lines.append("ORCC #$01" if one else "ANDCC #$FE")
            inv = want_inv
        elif m == "CLV":
            lines.append("ANDCC #$FD")
        elif m == "PHA":
            lines.append("PSHS A")
        elif m == "PLA":
            lines += ["PULS A", "TSTA"]
            wrong |= {V}
            new_nz = {"A"}
        elif m == "PHP":
            if C in self.live_in.get(self.plp_after(i.addr), set()):
                need_normal()
            lines.append("PSHS CC")
        elif m == "PLP":
            lines.append("PULS CC")
            inv = False
            new_nz = set()
        elif i.mode == "rel":
            t = i.arg
            if inv and C in self.live_in.get(t, set()):
                need_normal()
            bm = {"BRA": "BRA", "BCC": "BCC", "BCS": "BCS", "BEQ": "BEQ", "BNE": "BNE", "BMI": "BMI",
                  "BPL": "BPL", "BVC": "BVC", "BVS": "BVS"}[m]
            if inv and m in ("BCC", "BCS") and m != "BRA":
                bm = "BCS" if m == "BCC" else "BCC"
            lines.append(f"{bm} {self.lab(t)}")
            # (fall-through keeps the carry's sense; a label after resets it)
        elif m == "JMP" and i.arg == lay.trampoline:
            if inv:   # (a tail call)
                need_normal()
            lines.append("JMP [sd_tramp]")
        elif m == "JMP":
            if inv and C in self.live_in.get(i.arg, set()):
                need_normal()
            lines.append(f"JMP {self.lab(i.arg)}")
        elif m == "JSR":
            if i.arg == lay.trampoline:
                callee = set()
                for o in lay.vectors[:lay.code_vectors]:
                    callee |= self.live_in.get(lay.R + o, set())
            else:
                callee = self.live_in.get(i.arg, set())
            if C in callee:
                need_normal()
            if i.arg == lay.trampoline:
                lines.append("JSR [sd_tramp]")
            else:
                lines.append(f"JSR {self.lab(i.arg)}")
            inv = False
            new_nz = set()
        elif m in ("RTS", "RTI"):
            if C in self.live_in.get(i.addr, set()):
                need_normal()
            lines.append("RTS")
        else:
            raise SystemExit(f"{i}: not translated")

        # flags the 6809 lines get wrong that are read later and that the
        # 6502 instruction leaves alone: put them back
        bad = (wrong - defs) & live
        bad_def = wrong & defs & live
        if bad_def:
            raise SystemExit(f"{i}: flags {sorted(bad_def)} wrong but read")
        if bad and i.mode != "rel":
            if C in bad and any(x.startswith(("BCS X", "ORCC", "ANDCC")) for x in lines):
                raise SystemExit(f"{i}: carry clobbered")
            lines = self.preserve(lines, bad)
        return lines, inv, new_nz, True

    def optimize_zak_sid_copy(self):
        """Unroll only the recognised Zak SID-shadow copy; otherwise leave it alone.

        The emitted-code check is intentional: future flag/index translation
        changes must not silently invalidate this native replacement.
        """
        if self.lay is not ZakLayout:
            return False
        begin, end = 0x3FEC, 0x4017
        pattern = [
            (0x3FEC, "LDX", "imm", 6), (0x3FEE, "LDA", "abx", 0x4353),
            (0x3FF1, "TAY", "imp", None), (0x3FF2, "LDA", "abx", 0x439F),
            (0x3FF5, "STA", "aby", 0xD400), (0x3FF8, "LDA", "abx", 0x43A6),
            (0x3FFB, "STA", "aby", 0xD401), (0x3FFE, "CPX", "imm", 3),
            (0x4000, "BPL", "rel", 0x4014), (0x4002, "LDA", "abx", 0x438A),
            (0x4005, "STA", "aby", 0xD404), (0x4008, "LDA", "abx", 0x4368),
            (0x400B, "STA", "aby", 0xD405), (0x400E, "LDA", "abx", 0x436B),
            (0x4011, "STA", "aby", 0xD406), (0x4014, "DEX", "imp", None),
            (0x4015, "BPL", "rel", 0x3FEE),
        ]
        actual = [(a, i.mnem, i.mode, i.arg) for a, i in sorted(self.ins.items())
                  if begin <= a < end and i is not None]
        if actual != pattern:
            return False
        if any(begin < a < end for a in self.roots):
            return False
        for a, i in self.ins.items():
            if i is not None and not begin <= a < end:
                if i.mnem in ("JSR", "JMP", "BCC", "BCS", "BEQ", "BNE",
                              "BMI", "BPL", "BVC", "BVS", "BRA"):
                    if i.arg is not None and begin < i.arg < end:
                        return False
        first = next((k for k, line in enumerate(self.out)
                      if line.startswith("* $3FEC ")), None)
        last = next((k for k, line in enumerate(self.out)
                     if line.startswith("* $4017 ")), None)
        if first is None or last is None:
            return False
        if last and self.out[last - 1] == self.lab(end):
            last -= 1                 # keep an external label after the loop
        data = self.data
        expected = ["LDB #$06", "STB sd_rx+1", "LDX sd_rx",
                    f"LDA {data(0x4353)},X", "STA sd_ry+1",
                    f"LDA {data(0x439F)},X", "LDX sd_ry", "STA XSID_BASE+0,X",
                    "LDX sd_rx", f"LDA {data(0x43A6)},X", "LDX sd_ry",
                    "STA XSID_BASE+1,X", "LDB sd_rx+1", "CMPB #$03", "BPL L4014"]
        for source, reg in ((0x438A, 4), (0x4368, 5), (0x436B, 6)):
            expected += ["LDX sd_rx", f"LDA {data(source)},X", "LDX sd_ry",
                         f"STA XSID_BASE+{reg},X"]
        expected += ["DEC sd_rx+1", "BPL L3FEE"]
        instructions = [line.strip() for line in self.out[first:last]
                        if line.startswith("        ")]
        if instructions != expected:
            return False
        native = ["* native Zak SID-shadow copy (same register-write order)"]
        for index in range(6, -1, -1):
            # Keep the live table, rather than baking its values into code.
            # X remains the virtual Y index, as required by xreg_flow below.
            native += [f"        LDB {data(0x4353 + index)}",
                       "        STB sd_ry+1", "        LDX sd_ry"]
            pairs = [(0x439F, 0), (0x43A6, 1)]
            if index < 3:
                pairs += [(0x438A, 4), (0x4368, 5), (0x436B, 6)]
            for source, reg in pairs:
                native += [f"        LDA {data(source + index)}",
                           f"        STA XSID_BASE+{reg},X"]
        # Match the old loop's exit: A/X and virtual Y already match;
        # B=0, virtual X=$FF, and CMPB/DEC recreate its final N/Z/V/C.
        # No instruction in either sequence changes H or the IRQ masks.
        native += ["        LDB #$00", "        STB sd_rx+1",
                   "        CMPB #$03", "        DEC sd_rx+1"]
        self.out[first:last] = native
        return True

    def optimize_mm_state_swaps(self):
        """Use native X/Y and B for MM's recognised RAM-only swap routine.

        Retain the original conditional prefix; reject unknown variants,
        entry points or flag-preserving translations instead of guessing.
        """
        if self.lay is not MMLayout:
            return False
        begin, first, end = 0x51A5, 0x51A9, 0x52CF
        expected = [(begin, "CPX", "imm", 3),
                    (begin + 2, "BPL", "rel", first + 28)]
        pairs = []
        for k in range(21):
            a = first + 14 * k
            left, right = self.ins.get(a), self.ins.get(a + 4)
            if left is None or right is None:
                return False
            if not all(i.arg is not None and self.lay.core[0] <= i.arg < self.lay.core[1]
                       for i in (left, right)):
                return False
            pairs.append((a, left.arg, right.arg))
            expected += [(a, "LDA", "abx", left.arg), (a + 3, "PHA", "imp", None),
                         (a + 4, "LDA", "aby", right.arg), (a + 7, "STA", "abx", left.arg),
                         (a + 10, "PLA", "imp", None), (a + 11, "STA", "aby", right.arg)]
        expected.append((end, "RTS", "imp", None))
        actual = [(a, i.mnem, i.mode, i.arg) for a, i in sorted(self.ins.items())
                  if begin <= a <= end and i is not None]
        if actual != expected or any(begin < a <= end for a in self.roots):
            return False
        for a, i in self.ins.items():
            if i is not None and not begin <= a <= end:
                if i.mnem in ("JSR", "JMP", "BCC", "BCS", "BEQ", "BNE",
                              "BMI", "BPL", "BVC", "BVS", "BRA"):
                    if i.arg is not None and begin < i.arg <= end:
                        return False

        def comment_at(address):
            return next((k for k, line in enumerate(self.out)
                         if line.startswith(f"* ${address:04X} ")), None)

        def before_label(k, address):
            return k - 1 if k and self.out[k - 1] == self.lab(address) else k

        head, tail = comment_at(begin), comment_at(end)
        if head is None or tail is None:
            return False
        first_line = comment_at(first)
        if first_line is None:
            return False
        prefix = [re.sub(r"\bX\d+\b", "X", line.strip())
                  for line in self.out[head:first_line] if not line.startswith("*")]
        if prefix != ["LDB sd_rx+1", "CMPB #$03", "BCS X", "ORCC #$01", "BRA X",
                      "X ANDCC #$FE", "X", "BPL L51C5"]:
            return False
        if self.out[tail + 1:tail + 2] != ["        RTS"]:
            return False
        replacements = []
        for a, left, right in pairs:
            lo, hi = comment_at(a), comment_at(a + 14)
            if lo is None or hi is None:
                return False
            hi = before_label(hi, a + 14)
            l, r = self.data(left), self.data(right)
            code = [line.strip() for line in self.out[lo:hi] if line.startswith("        ")]
            if code != ["LDX sd_rx", f"LDA {l},X", "PSHS A", "LDX sd_ry", f"LDA {r},X",
                        "LDX sd_rx", f"STA {l},X", "PULS A", "TSTA", "LDX sd_ry", f"STA {r},X"]:
                return False
            replacements.append((lo, hi, [f"        LDA {l},X", f"        LDB {r},Y",
                                          f"        STB {l},X", f"        STA {r},Y"]))
        # Insert from the end so all validated source offsets remain valid.
        # The original B held virtual X; final A supplied N/Z and V=0.
        # PULS Y does not change flags; C/H and interrupt masks are retained.
        self.out[before_label(tail, end):before_label(tail, end)] = [
            "        LDX sd_ry", "        LDB sd_rx+1", "        TSTA", "        PULS Y"]
        for lo, hi, native in reversed(replacements):
            self.out[lo:hi] = native
        self.out[head:head] = ["* native MM state swaps (original RAM access order)",
                              "        PSHS Y", "        LDX sd_rx", "        LDY sd_ry"]
        return True

    def optimize_mm_step_table(self):
        """Replace only MM's recognised 31-step table-builder translation."""
        if self.lay is not MMLayout:
            return False
        begin = self.lay.R + 0x4D2
        step, low, high = 0x545C, 0x54A3, 0x54C4
        rows = [(0, "STA", "abs", step), (3, "LDA", "imm", 0),
                (5, "STA", "abs", high), (8, "LDX", "abs", step),
                (11, "DEX", "imp", None), (12, "DEX", "imp", None),
                (13, "STX", "abs", low), (16, "TXA", "imp", None),
                (17, "LDX", "imm", 1), (19, "LDY", "imm", 0),
                (21, "CLC", "imp", None), (22, "ADC", "abs", step),
                (25, "STA", "abx", low), (28, "PHA", "imp", None),
                (29, "BCC", "rel", begin + 32), (31, "INY", "imp", None),
                (32, "TYA", "imp", None), (33, "STA", "abx", high),
                (36, "PLA", "imp", None), (37, "INX", "imp", None),
                (38, "CPX", "imm", 32), (40, "BMI", "rel", begin + 21),
                (42, "RTS", "imp", None)]
        expected = [(begin + o, m, mode, arg) for o, m, mode, arg in rows]
        actual = [(a, i.mnem, i.mode, i.arg) for a, i in sorted(self.ins.items())
                  if begin <= a < begin + 43 and i is not None]
        if actual != expected or any(begin < a < begin + 43 for a in self.roots):
            return False
        for a, i in self.ins.items():
            if i is not None and not begin <= a < begin + 43:
                if i.mnem in ("JSR", "JMP", "BCC", "BCS", "BEQ", "BNE",
                              "BMI", "BPL", "BVC", "BVS", "BRA"):
                    if i.arg is not None and begin < i.arg < begin + 43:
                        return False
        first = next((k for k, line in enumerate(self.out)
                      if line.startswith(f"* ${begin:04X} ")), None)
        ret = next((k for k, line in enumerate(self.out)
                    if line.startswith(f"* ${begin + 42:04X} ")), None)
        if first is None or ret is None:
            return False
        last = next((k + 1 for k in range(ret + 1, len(self.out))
                     if self.out[k].strip() == "RTS"), None)
        if last is None:
            return False
        data = self.data
        d, lo, hi = data(step), data(low), data(high)
        loop, carry = self.lab(begin + 21), self.lab(begin + 32)
        code = [re.sub(r"\bX\d+\b", "X", line.strip())
                for line in self.out[first:last] if not line.startswith("*")]
        if code != [f"STA {d}", "LDA #$00", f"STA {hi}", f"LDB {d}", "STB sd_rx+1",
                    "DEC sd_rx+1", "DEC sd_rx+1", "LDB sd_rx+1", f"STB {lo}",
                    "LDA sd_rx+1", "LDB #$01", "STB sd_rx+1", "LDB #$00", "STB sd_ry+1",
                    loop, "ANDCC #$FE", f"ADCA {d}", "LDX sd_rx", f"STA {lo},X",
                    "PSHS A", f"BCC {carry}", "INC sd_ry+1", carry, "LDA sd_ry+1",
                    f"STA {hi},X", "PULS A", "TSTA", "INC sd_rx+1", "LDB sd_rx+1",
                    "CMPB #$20", f"BMI {loop}", "BCS X", "ORCC #$01", "BRA X",
                    "X ANDCC #$FE", "X", "RTS"]:
            return False
        native_loop, native_carry = "sd_mm_step_loop", "sd_mm_step_carry"
        self.out[first:last] = [
            "* native MM music step-table builder", f"        STA {d}",
            "        LDB #$00", f"        STB {hi}", "        SUBA #$02",
            f"        STA {lo}", "        TFR A,B", "        CLRA", "        LDX #$0001",
            native_loop, f"        ADDB {d}", f"        STB {lo},X",
            f"        BCC {native_carry}", "        INCA", native_carry,
            f"        STA {hi},X", "        LEAX 1,X", "        CMPX #$0020",
            f"        BNE {native_loop}",
            # A/B are the accumulator high/low. Restore the old virtual Y,
            # final A=low, B=32, physical X=31 and N/Z/V/C from CPX/RTS.
            # INCA (not ADCA #0) retains H from the final low-byte addition.
            "        STA sd_ry+1", "        TFR B,A", "        LDB #$20",
            "        STB sd_rx+1", "        LDX #$001F", "        CMPB #$20",
            "        ORCC #$01", "        RTS"]
        return True

    # -- the data --
    def emit_data(self):
        lay = self.lay
        out = self.out
        lo = min(self.core_data) & ~0xF
        hi = max(max(self.core_data) + 0x40, max(b + 45 for b in lay.chan_buffers),
                 (lay.vec_hi or 0) + 9)
        hi = min(hi, lay.core[1])
        out.append("* the driver's variables and tables (from the C64 engine)")
        out.append(f"sd_m EQU sd_md-${lo - lay.core[0]:04X}")
        out.append("sd_md")
        self.fcb(self.core_img[lo:hi])
        self.core_range = (lo, hi)
        out.append("* the music resource (code and tables)")
        out.append("sd_r1")
        self.fcb(self.res)
        out.append("sd_present FCB 1")
        out.append("sd_tramp FDB 0")
        out.append("sd_rx FDB 0")
        out.append("sd_ry FDB 0")
        out.append(f"sd_zp RMB {2 * len(lay.zp_pairs)}")
        for name in lay.smc.values():
            out.append(f"{name} FDB 0")
        for name in lay.externals.values():
            out.append(f"{name} FCB 0")
        for name in ("sd_res_hi", "sd_res_lo", "sd_res_lock"):
            out.append(f"{name} RMB 128")
        # sd_setup: the tables that held addresses on the C64
        out.append("* sd_setup: vectors (translated routines / the resource's tables),")
        out.append("* the relocation mark, the resource table for 1-5")
        out.append("sd_setup")
        for k, o in enumerate(lay.vectors):
            t = self.lab(lay.R + o) if k < lay.code_vectors else f"sd_r1+${o:04X}"
            out.append(f"        LDD #{t}")
            out.append(f"        STB {self.data(lay.vec_lo + k)}")
            out.append(f"        STA {self.data(lay.vec_hi + k)}")
        out.append("        LDD #sd_r1")
        if lay.reloc_mark:
            out.append(f"        STB {self.data(lay.reloc_mark[0])}")
            out.append(f"        STA {self.data(lay.reloc_mark[1])}")
        hi_t, lo_t = "sd_res_hi", "sd_res_lo"
        for rid in lay.code_res:
            out.append(f"        STA {hi_t}+{rid}")
            out.append(f"        STB {lo_t}+{rid}")
        for k, b in enumerate(lay.chan_buffers):
            out.append(f"        LDD #{self.data(b)}")
            out.append(f"        STA {hi_t}+{3 + k}")
            out.append(f"        STB {lo_t}+{3 + k}")
        out.append("        RTS")
        # the calls the glue makes
        for name, lines in lay.api.items():
            out.append(f"sd_{name}")
            for ln in lines:
                ln = re.sub(r"\{D:([0-9A-F]{4})\}", lambda m: self.data(int(m.group(1), 16)), ln)
                ln = re.sub(r"\{L:([0-9A-F]{4})\}", lambda m: self.lab(int(m.group(1), 16)), ln)
                ln = re.sub(r"\{L:(\w+)\}", lambda m: self.lab(lay.R + lay.res_entries[m.group(1)]), ln)
                ln = ln.replace("@", f"sd_{name}_")
                out.append(ln if ln.startswith("sd_") else "        " + ln)

    def fcb(self, data):
        for k in range(0, len(data), 16):
            self.out.append("        FCB " + ",".join(f"${b:02X}" for b in data[k:k + 16]))

    def text(self, title):
        hdr = [f"* {title}", "* generated by tools/coco3/sid6502.py from the C64 disks: not to be",
               "* shared (it is the game's code)", "        PRAGMA autobranchlength",
               "        SECTION code"]
        exports = API + ["sd_setup", "sd_res_hi", "sd_res_lo", "sd_res_lock", "sd_present"]
        hdr += [f"{e} EXPORT" for e in exports]
        return "\n".join(hdr + self.out + ["        ENDSECTION", ""])


API = ["sd_init", "sd_start", "sd_stop", "sd_stop_music", "sd_stop_all", "sd_tick",
       "sd_playing", "sd_music_on"]


def load(d1, d2, engine_disk=None):
    """The game, its layout, the engine at its address, the code resource.
    The engine is a CBM file on disk 1 (Maniac Mansion) or on the boot
    disk's side (Zak: engine_disk)."""
    import c64data
    g = c64data.C64Game(d1, d2)
    lay = LAYOUTS[g.game]
    if engine_disk:
        prg = c64data.cbm_file(open(engine_disk, "rb").read(), lay.engine_file)
    else:
        try:
            prg = c64data.cbm_file(g.disks[1], lay.engine_file)
        except (SystemExit, IndexError):
            raise SystemExit(f"{lay.engine_file} isn't on {d1}: give the side with it "
                             "(--engine-disk, C64BOOT=)")
    if prg[:2] != b"\x00\x04":
        raise SystemExit(f"{lay.engine_file} doesn't load at $0400")
    img = bytearray(0x10000)
    img[0x400:0x400 + len(prg) - 2] = prg[2:]
    return lay, img, bytes(g.sound(1))


STUB = "\n".join(
    ["* the C64 sound driver: none (no C64 disks given to the build)", "        SECTION code"] +
    [f"{n} EXPORT" for n in API + ["sd_setup", "sd_res_hi", "sd_res_lo", "sd_res_lock",
                                    "sd_present"]] +
    ["sd_present FCB 0"] + API + ["sd_setup", "        CLRB", "        RTS",
                                  "sd_res_hi RMB 128", "sd_res_lo RMB 128", "sd_res_lock RMB 128",
                                  "        ENDSECTION", ""])


def write_if_changed(path, text):
    try:
        with open(path) as f:
            if f.read() == text:
                return
    except OSError:
        pass
    with open(path, "w") as f:
        f.write(text)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("files", nargs="+", help="DISK1.d64 DISK2.d64 OUT.asm, or OUT.asm with --stub")
    ap.add_argument("--stub", action="store_true")
    ap.add_argument("--engine-disk", help="the side holding the engine file (Zak: disk 1 side A)")
    a = ap.parse_args()
    if a.stub:
        write_if_changed(a.files[-1], STUB)
        return
    if len(a.files) != 3:
        ap.error("DISK1.d64 DISK2.d64 OUT.asm")
    lay, img, res = load(a.files[0], a.files[1], a.engine_disk)
    t = Translator(img, res, lay)
    t.walk()
    t.liveness()
    t.xreg_flow()
    t.translate()
    t.emit_data()
    write_if_changed(a.files[2], t.text(f"{lay.name}'s C64 sound driver, for the 6809"))
    n = sum(1 for i in t.ins.values() if i is not None)
    print(f"{a.files[2]}: {n} instructions", file=sys.stderr)


if __name__ == "__main__":
    main()
