#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Headless CoCo 3 test harness for SPUTM-CoCo builds.

Not an emulator for playing: it models just enough of a 512K CoCo 3 to run
the engine's own code and check what it did, without any Tandy ROMs.

  - 6809 CPU from the MC6809 package (pip install MC6809)
  - 512K RAM, GIME MMU task 0 and the $FE00 constant page
  - GIME video registers, palette and the vertical border IRQ at 60 Hz
  - PIA and SAM registers as plain latches
  - GIME $FF90-$FF9F read back as $FF and MMU registers with bits 6-7 set,
    so read-modify-write of write-only registers fails here as it does on
    hardware

It reads a SPUTM.BIN-style file straight out of a .dsk image (through the
Disk BASIC directory and FAT, as LOADM would), loads it through Disk BASIC's
default memory map, and jumps to the exec address. Afterwards it can save
the visible screen as a PNG and report memory contents.

Usage:
  coco3sim.py DISK.DSK [--file SPUTM.BIN] [--frames N] [--png OUT.PNG]
              [--png-at FRAME:OUT.PNG ...] [--json OUT.JSON]
"""

import os
import argparse
import json
import struct
import sys

from MC6809.components.cpu6809 import CPU
from MC6809.core.configs import BaseConfig

CPU_HZ = 1_789_773
CYCLES_PER_FRAME = CPU_HZ // 60
BOOT_MAP = [0x38 + i for i in range(8)]

# ---- disk image (independent of tools/coco3/mkdsk.py on purpose) ---------------


def read_dsk_file(path, name):
    raw = open(path, "rb").read()
    header = len(raw) % 256
    spt, sides = 18, 1
    if header >= 1:
        spt = raw[0]
    if header >= 2:
        sides = raw[1]
    body = raw[header:]

    def sector(track, side, num):
        off = ((track * sides + side) * spt + (num - 1)) * 256
        return body[off:off + 256]

    fat = sector(17, 0, 2)[:68]
    base, _, ext = name.upper().partition(".")
    want = base.ljust(8).encode() + ext.ljust(3).encode()
    for s in range(3, 12):
        sec = sector(17, 0, s)
        for e in range(8):
            entry = sec[e * 32:(e + 1) * 32]
            if entry[0] == 0xFF:
                raise FileNotFoundError(name)
            if entry[:11] != want:
                continue
            gran = entry[13]
            last_bytes = struct.unpack(">H", entry[14:16])[0]
            data = bytearray()
            while True:
                track = gran // 2
                if track >= 17:
                    track += 1
                first = 1 + (gran % 2) * 9
                nxt = fat[gran]
                count = (nxt & 0x3F) if nxt >= 0xC0 else 9
                for k in range(count):
                    data += sector(track, 0, first + k)
                if nxt >= 0xC0:
                    break
                gran = nxt
            return bytes(data[:len(data) - 256 + last_bytes])
    raise FileNotFoundError(name)


def parse_decb_bin(data):
    segs, pos = [], 0
    while True:
        kind = data[pos]
        length, addr = struct.unpack_from(">HH", data, pos + 1)
        pos += 5
        if kind == 0:
            segs.append((addr, data[pos:pos + length]))
            pos += length
        else:
            return segs, addr

# ---- machine ---------------------------------------------------------------


class Machine:
    def __init__(self):
        # SIM_RAM_K: 1024 or 2048 for a RAM expansion (blocks past $3F)
        self.ram = bytearray(int(os.environ.get("SIM_RAM_K", "512")) * 1024)
        self.blocks = len(self.ram) // 0x2000 - 1
        self.mmu = list(BOOT_MAP)
        self.io = bytearray(0x100)          # $FF00-$FFFF latches
        self.init0 = 0x00                   # MMU off until the program sets it
        self.irq_mask = 0
        self.irq_pending = 0
        self.palette = [0] * 16
        self.writes = {}                    # register -> number of writes
        # Input devices, set by tests:
        self.keys_down = set()              # (row, column) of the key matrix
        self.buttons = 0                    # $FF00 bits 0-3 pulled low
        # Analog axes in DAC units (0.0-64.0): right x/y, left x/y
        self.analog = {"rx": 32.0, "ry": 32.0, "lx": 32.0, "ly": 32.0}
        self.io[0x02] = 0xFF
        # GIME timer and FIRQ
        self.firq_mask = 0
        self.firq_pending = 0
        self.timer_value = 0
        self.timer_count = 0
        self.timer_fast = False            # INIT1 bit 5: 279 ns clock
        self.dac_log = None                # list of (cycle, value, audible) when enabled
        # Speech/Sound Cartridge at $FF7D/$FF7E: a byte written to $FF7E
        # keeps it busy (status bit 7 clear) for ssc_busy_cycles
        self.ssc_present = True
        # A Games Master Cartridge in Multi-Pak slot gmc_slot (0-3), or None:
        # its SN76489 takes writes at $FF41 while the slot is selected, and
        # its square wave reads back on the single-bit sound line ($FF22 bit 1)
        self.gmc_slot = None
        self.gmc_log = []                  # (cycle, byte) written to it
        self.midi_present = False          # a MIDI Maestro: its 6850 at $FF6E
        self.midi_log = []                 # bytes written to $FF6F
        self.ssc_busy_cycles = 470         # about what MAME's emulation shows
        self.ssc_busy_until = 0
        self.ssc_log = []                  # (cycle, byte) written to $FF7E
        self.ssc_resets = 0
        # SuperSprite FM+ (native setting): YM2413 at $FF76/$FF77, YM2149 at
        # $FF7C (register) / $FF7D (data). Replaces the Speech/Sound
        # Cartridge on these ports when fm_present is set.
        self.fm_present = False
        self.fm_log = []                   # (cycle, register, value) for the YM2413
        self.fm_reg = 0
        self.fm_reg_at = 0
        self.ssg_regs = [0] * 16
        self.ssg_addr = 0
        # xSID: a SID's 29 registers from sid_base when sid_base is set;
        # voice 3's oscillator ($1B) reads as noise
        self.sid_base = None
        self.sid_slot = 0                  # Multi-Pak slot ($FF7F bits 0-1)
        self.sid_off_slot = 0              # SID accesses with another slot picked
        self.sid_log = []                  # (cycle, register, value)
        self.sid_lfsr = 0x7FFFF8
        self.now = 0                       # CPU cycle count, kept by Sim

    # address translation
    def phys(self, addr):
        if 0xFE00 <= addr <= 0xFEFF and self.init0 & 0x08:
            return 0x3F * 0x2000 + (addr & 0x1FFF)
        slot = addr >> 13
        block = self.mmu[slot] if self.init0 & 0x40 else BOOT_MAP[slot]
        return (block & self.blocks) * 0x2000 + (addr & 0x1FFF)

    def read_byte(self, addr):
        addr &= 0xFFFF
        if addr >= 0xFF00:
            if addr >= 0xFFF0:                     # vectors from block $3F
                return self.ram[0x3F * 0x2000 + (addr & 0x1FFF)]
            if addr == 0xFF92:
                value = self.irq_pending & self.irq_mask
                self.irq_pending = 0
                return value
            if addr == 0xFF93:
                value = self.firq_pending & self.firq_mask
                self.firq_pending = 0
                return value
            if 0xFF90 <= addr <= 0xFF9F:
                return 0xFF                        # write-only on a real GIME
            if 0xFFA0 <= addr <= 0xFFA7:
                return self.mmu[addr - 0xFFA0] | 0xC0   # bits 6-7 undefined
            if self.sid_base is not None and self.sid_base <= addr < self.sid_base + 0x1D:
                if self.io[0x7F] & 3 != self.sid_slot:
                    self.sid_off_slot += 1
                    return 0xFF
                if addr - self.sid_base == 0x1B:
                    b = ((self.sid_lfsr >> 22) ^ (self.sid_lfsr >> 17)) & 1
                    self.sid_lfsr = ((self.sid_lfsr << 1) | b) & 0x7FFFFF
                    return self.sid_lfsr & 0xFF
                return 0                           # write-only registers read 0
            if addr == 0xFF00:
                return self.read_pia0_a()
            if addr == 0xFF22 and self.gmc_slot is not None \
                    and self.io[0x7F] & 3 == self.gmc_slot and self.gmc_log:
                return 0xFF if (self.now // 500) & 1 else 0xFD
            if addr in (0xFF20, 0xFF22):
                return 0xFF
            if addr == 0xFF7D:
                if self.fm_present:
                    return self.ssg_regs[self.ssg_addr & 0x0F]
                # the Speech/Sound Cartridge's reset port reads $FF; with
                # nothing there the floating bus shows the last byte fetched
                return 0xFF if self.ssc_present else 0x7D
            if addr == 0xFF6E and self.midi_present:
                return 0x02                # (ready for a byte)
            if addr == 0xFF7E:
                if self.ssc_present and not self.fm_present:
                    return 0x7F if self.now < self.ssc_busy_until else 0xFF
                return 0x7E                        # floating bus: the address's low byte
            return self.io[addr - 0xFF00]
        return self.ram[self.phys(addr)]

    def write_byte(self, addr, value):
        addr &= 0xFFFF
        value &= 0xFF
        if addr >= 0xFF00:
            self.writes[addr] = self.writes.get(addr, 0) + 1
            self.io[addr - 0xFF00] = value
            if addr == 0xFF90:
                self.init0 = value
            elif addr == 0xFF91:
                self.timer_fast = bool(value & 0x20)
            elif addr == 0xFF92:
                self.irq_mask = value
            elif addr == 0xFF93:
                self.firq_mask = value
            elif addr in (0xFF94, 0xFF95):
                self.timer_value = ((self.io[0x94] & 0x0F) << 8) | self.io[0x95]
                self.timer_count = self.timer_value
            elif addr == 0xFF20 and self.dac_log is not None:
                # (cycle, value, audible): audible when sound output is on
                # (PIA1 CB2, $FF23 bit 3) and both select lines pick the DAC
                audible = bool(self.io[0x23] & 0x08) and not (self.io[0x01] & 0x08) \
                    and not (self.io[0x03] & 0x08)
                self.dac_log.append((self.now, value, audible))
            elif self.sid_base is not None and self.sid_base <= addr < self.sid_base + 0x19:
                if self.io[0x7F] & 3 == self.sid_slot:
                    self.sid_log.append((self.now, addr - self.sid_base, value))
                elif addr != 0xFF40:               # ($FF40 off-slot: the floppy's DSKREG)
                    self.sid_off_slot += 1
            elif addr == 0xFF41 and self.gmc_slot is not None \
                    and self.io[0x7F] & 3 == self.gmc_slot:
                self.gmc_log.append((self.now, value))
            elif addr == 0xFF6F and self.midi_present:
                self.midi_log.append(value)
            elif addr == 0xFF76 and self.fm_present:
                self.fm_reg, self.fm_reg_at = value, self.now
            elif addr == 0xFF77 and self.fm_present:
                self.fm_log.append((self.now, self.fm_reg, value, self.now - self.fm_reg_at))
            elif addr == 0xFF7C and self.fm_present:
                self.ssg_addr = value
            elif addr == 0xFF7D and self.fm_present:
                self.ssg_regs[self.ssg_addr & 0x0F] = value
            elif addr == 0xFF7E and self.ssc_present and not self.fm_present:
                self.ssc_log.append((self.now, value))
                self.ssc_busy_until = self.now + self.ssc_busy_cycles
            elif addr == 0xFF7D and self.ssc_present and not self.fm_present and value & 1:
                self.ssc_resets += 1
            elif 0xFFA0 <= addr <= 0xFFA7:
                self.mmu[addr - 0xFFA0] = value & self.blocks
            elif 0xFFB0 <= addr <= 0xFFBF:
                self.palette[addr - 0xFFB0] = value & 0x3F
            return
        self.ram[self.phys(addr)] = value

    def tick_timer(self, cycles):
        """Advance the GIME timer by `cycles` CPU cycles (1.79 MHz). The fast
        source runs at twice the CPU clock; the slow one every 114 cycles
        (63.5 us). On reaching zero it reloads and flags TMR ($20)."""
        if not self.timer_value:
            return
        ticks = cycles * 2 if self.timer_fast else 0
        if not self.timer_fast:
            self._slow_acc = getattr(self, "_slow_acc", 0) + cycles
            ticks, self._slow_acc = divmod(self._slow_acc, 114)
        while ticks > 0:
            if ticks < self.timer_count:
                self.timer_count -= ticks
                break
            ticks -= self.timer_count
            self.timer_count = self.timer_value + 1
            self.firq_pending |= 0x20
            self.irq_pending |= 0x20

    def read_pia0_a(self):
        """Keyboard rows (bits 0-6, low = pressed in a strobed column),
        joystick buttons (bits 0-3, low = pressed, whatever the strobe) and
        the joystick comparator (bit 7 = axis above the DAC)."""
        strobe = self.io[0x02]
        rows = 0x7F
        for row, col in self.keys_down:
            if not strobe & (1 << col):
                rows &= ~(1 << row)
        rows &= ~self.buttons & 0x7F
        axis = ("l" if self.io[0x03] & 0x08 else "r") + ("y" if self.io[0x01] & 0x08 else "x")
        dac = self.io[0x20] >> 2
        return rows | (0x80 if self.analog[axis] > dac else 0)

    def read_word(self, addr):
        return (self.read_byte(addr) << 8) | self.read_byte(addr + 1)

    def write_word(self, addr, value):
        self.write_byte(addr, value >> 8)
        self.write_byte(addr + 1, value)

    # video
    def screen_rgb(self):
        vmode, vres = self.io[0x98], self.io[0x99]
        if vmode != 0x80 or vres not in (0x3E, 0x7E):
            raise RuntimeError(f"unsupported video mode VMODE=${vmode:02X} VRES=${vres:02X}")
        start = (self.io[0x9D] << 11) | (self.io[0x9E] << 3)
        # $FF9F: HVEN gives 256-byte rows, shown from a horizontal offset
        hoff = self.io[0x9F]
        stride, xoff = (256, (hoff & 0x7F) * 2) if hoff & 0x80 else (160, 0)
        lut = []
        for p in self.palette:
            r = ((p >> 4) & 2) | ((p >> 2) & 1)
            g = ((p >> 3) & 2) | ((p >> 1) & 1)
            b = ((p >> 2) & 2) | (p & 1)
            lut.append((r * 85, g * 85, b * 85))
        pixels = []
        for y in range(225 if vres == 0x7E else 200):
            row = start + y * stride
            for x in range(160):
                at = (xoff + x) & 0xFF if hoff & 0x80 else x
                byte = self.ram[(row + at) & 0x7FFFF]
                pixels.append(lut[byte >> 4])
                pixels.append(lut[byte & 0x0F])
        return pixels


class SimConfig(BaseConfig):
    RAM_START, RAM_END, ROM_START, ROM_END = 0, 0xFFFF, 0x10000, 0x10000


# ---- cycle counting -----------------------------------------------------------
# The MC6809 package executes instructions correctly but its cycle counts
# leave out what indexed addressing and PSH/PUL cost. CMOC's code is mostly
# indexed, so its counts ran 1.5-2x fast. Sim.step() computes each
# instruction's cycles itself from the Motorola datasheet:
#   base cycles (the package's opcode table, two entries corrected)
#   + indexed postbyte extra   + 1 per byte pushed or pulled
#   + 1 for a taken long conditional branch   RTI with E set: 15

BASE_FIX = {0x1F: 6, 0x7E: 4}            # TFR, JMP extended


def indexed_extra(pb):
    if not pb & 0x80:
        return 1                         # 5-bit offset
    ind = pb & 0x10
    mode = pb & 0x0F
    table = {0x0: (2, None), 0x1: (3, 6), 0x2: (2, None), 0x3: (3, 6),
             0x4: (0, 3), 0x5: (1, 4), 0x6: (1, 4), 0x8: (1, 4), 0x9: (4, 7),
             0xB: (4, 7), 0xC: (1, 4), 0xD: (5, 8), 0xF: (None, 5)}
    plain, indirect = table.get(mode, (0, 0))
    return (indirect if ind else plain) or 0


def stack_bytes(pb):
    return sum(2 if bit in (0x80, 0x40, 0x20, 0x10) else 1
               for bit in (0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01) if pb & bit)


def is_indexed(op):
    low = op & 0xFF
    if op < 0x100 and 0x30 <= low <= 0x33:
        return True                      # LEAX/LEAY/LEAS/LEAU
    return (low & 0xF0) in (0x60, 0xA0, 0xE0) and (op < 0x100 or (low & 0xF0) != 0x60)


class Sim:
    def __init__(self, machine):
        self.m = machine
        self.cpu = CPU(machine, SimConfig({"verbosity": None, "trace": None}))
        self.frame = 0
        self.next_vsync = CYCLES_PER_FRAME

    def step(self):
        """Execute one instruction and charge datasheet-accurate cycles."""
        cpu, m = self.cpu, self.m
        pc = cpu.program_counter.value
        before = cpu.cycles
        b0 = m.read_byte(pc)
        if b0 in (0x10, 0x11):
            op, pb_addr = (b0 << 8) | m.read_byte(pc + 1), pc + 2
            if op not in cpu.opcode_dict:
                # A real 6809 ignores a page prefix before an opcode it
                # doesn't extend ($10 $4F runs as CLRA; the 6309 test in
                # platform.c relies on that): skip it, one cycle.
                cpu.program_counter.set(pc + 1)
                self.step()
                cpu.cycles += 1
                m.now = cpu.cycles
                m.tick_timer(1)
                return
        else:
            op, pb_addr = b0, pc + 1
        base = BASE_FIX.get(op) or cpu.opcode_dict[op][0] if op in cpu.opcode_dict else 0
        extra = 0
        if op in (0x34, 0x35, 0x36, 0x37):
            extra = stack_bytes(m.read_byte(pb_addr))
        elif is_indexed(op):
            extra = indexed_extra(m.read_byte(pb_addr))
        cpu.get_and_call_next_op()
        if 0x1021 <= op <= 0x102F and cpu.program_counter.value != pc + 4:
            extra += 1
        if op == 0x3B and cpu.E:
            base = 15
        cpu.cycles = before + base + extra
        m.now = cpu.cycles
        m.tick_timer(base + extra)

    def boot_like_disk_basic(self):
        """State Disk BASIC leaves behind: IRQ vector table in the constant
        page pointing at an RTI, and $FFF8 pointing at $FEF7."""
        m = self.m
        m.init0 = 0x4C                         # Disk BASIC runs with the MMU on
        m.io[0x90] = 0x4C
        rti = 0xFE00
        m.ram[0x3F * 0x2000 + 0x1E00] = 0x3B   # RTI
        for vec in (0xFEEE, 0xFEF1, 0xFEF4, 0xFEF7, 0xFEFA, 0xFEFD):
            off = 0x3F * 0x2000 + (vec & 0x1FFF)
            m.ram[off:off + 3] = bytes([0x7E, rti >> 8, rti & 0xFF])
        for vec, target in ((0xFFF2, 0xFEEE), (0xFFF4, 0xFEF1), (0xFFF6, 0xFEF4),
                            (0xFFF8, 0xFEF7), (0xFFFA, 0xFEFA), (0xFFFC, 0xFEFD)):
            off = 0x3F * 0x2000 + (vec & 0x1FFF)
            m.ram[off:off + 2] = bytes([target >> 8, target & 0xFF])

    def loadm(self, data):
        segs, exec_addr = parse_decb_bin(data)
        for addr, payload in segs:
            for i, b in enumerate(payload):
                self.m.write_byte(addr + i, b)
        return segs, exec_addr

    def start(self, pc, sp=0x7F00):
        self.cpu.system_stack_pointer.set(sp)
        self.cpu.program_counter.set(pc)
        self.cpu.set_cc(0x00)

    def take_irq(self):
        cpu = self.cpu
        before = cpu.cycles
        cpu.E = 1
        cpu.push_irq_registers()
        cpu.I = 1
        cpu.program_counter.set(self.m.read_word(0xFFF8))
        cpu.cycles = before + 19                 # IRQ entry, entire state

    def take_firq(self):
        cpu = self.cpu
        before = cpu.cycles
        cpu.E = 0
        cpu.push_firq_registers()
        cpu.F = 1
        cpu.I = 1
        cpu.program_counter.set(self.m.read_word(0xFFF6))
        cpu.cycles = before + 10                 # FIRQ entry, PC and CC only

    def run_frames(self, frames, max_cycles_per_frame=None):
        cpu, m = self.cpu, self.m
        target = self.frame + frames
        while self.frame < target:
            while cpu.cycles < self.next_vsync:
                self.step()
                if m.firq_pending & m.firq_mask and m.init0 & 0x10 and not cpu.F:
                    self.take_firq()
                elif m.irq_pending & m.irq_mask & 0x08 and m.init0 & 0x20 and not cpu.I:
                    self.take_irq()
            self.next_vsync += CYCLES_PER_FRAME
            self.frame += 1
            m.irq_pending |= 0x08


def save_png(machine, path, scale=2):
    from PIL import Image
    px = machine.screen_rgb()
    img = Image.new("RGB", (320, len(px) // 320))
    img.putdata(px)
    img = img.resize((320 * scale, img.height * scale), Image.NEAREST)
    img.save(path)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("dsk")
    ap.add_argument("--file", default="SPUTM.BIN")
    ap.add_argument("--frames", type=int, default=30)
    ap.add_argument("--png")
    ap.add_argument("--png-at", action="append", default=[], metavar="FRAME:PATH")
    ap.add_argument("--json")
    args = ap.parse_args()

    machine = Machine()
    sim = Sim(machine)
    sim.boot_like_disk_basic()
    segs, exec_addr = sim.loadm(read_dsk_file(args.dsk, args.file))
    sim.start(exec_addr)

    shots = sorted((int(f), p) for f, _, p in (s.partition(":") for s in args.png_at))
    for frame, path in shots:
        sim.run_frames(frame - sim.frame)
        save_png(machine, path)
    if sim.frame < args.frames:
        sim.run_frames(args.frames - sim.frame)
    if args.png:
        save_png(machine, args.png)

    report = {
        "segments": [[f"${a:04X}", len(p)] for a, p in segs],
        "exec": f"${exec_addr:04X}",
        "frames": sim.frame,
        "cycles": sim.cpu.cycles,
        "pc": f"${sim.cpu.program_counter.value:04X}",
        "init0": f"${machine.init0:02X}",
        "mmu": [f"${b:02X}" for b in machine.mmu],
        "vmode": f"${machine.io[0x98]:02X}",
        "vres": f"${machine.io[0x99]:02X}",
        "palette": [f"${p:02X}" for p in machine.palette],
        "irq_mask": f"${machine.irq_mask:02X}",
    }
    if args.json:
        with open(args.json, "w") as f:
            json.dump(report, f, indent=1)
    print(json.dumps(report))
    return 0


if __name__ == "__main__":
    sys.exit(main())
