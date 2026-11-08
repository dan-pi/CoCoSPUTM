#!/usr/bin/env python3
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
        self.ram = bytearray(512 * 1024)
        self.mmu = list(BOOT_MAP)
        self.io = bytearray(0x100)          # $FF00-$FFFF latches
        self.init0 = 0x00                   # MMU off until the program sets it
        self.irq_mask = 0
        self.irq_pending = 0
        self.palette = [0] * 16
        self.writes = {}                    # register -> number of writes

    # address translation
    def phys(self, addr):
        if 0xFE00 <= addr <= 0xFEFF and self.init0 & 0x08:
            return 0x3F * 0x2000 + (addr & 0x1FFF)
        slot = addr >> 13
        block = self.mmu[slot] if self.init0 & 0x40 else BOOT_MAP[slot]
        return (block & 0x3F) * 0x2000 + (addr & 0x1FFF)

    def read_byte(self, addr):
        addr &= 0xFFFF
        if addr >= 0xFF00:
            if addr >= 0xFFF0:                     # vectors from block $3F
                return self.ram[0x3F * 0x2000 + (addr & 0x1FFF)]
            if addr == 0xFF92:
                value = self.irq_pending & self.irq_mask
                self.irq_pending = 0
                return value
            if 0xFF90 <= addr <= 0xFF9F and addr != 0xFF93:
                return 0xFF                        # write-only on a real GIME
            if 0xFFA0 <= addr <= 0xFFA7:
                return self.mmu[addr - 0xFFA0] | 0xC0   # bits 6-7 undefined
            if addr in (0xFF00, 0xFF02, 0xFF20, 0xFF22):
                return 0xFF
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
            elif addr == 0xFF92:
                self.irq_mask = value
            elif 0xFFA0 <= addr <= 0xFFA7:
                self.mmu[addr - 0xFFA0] = value & 0x3F
            elif 0xFFB0 <= addr <= 0xFFBF:
                self.palette[addr - 0xFFB0] = value & 0x3F
            return
        self.ram[self.phys(addr)] = value

    def read_word(self, addr):
        return (self.read_byte(addr) << 8) | self.read_byte(addr + 1)

    def write_word(self, addr, value):
        self.write_byte(addr, value >> 8)
        self.write_byte(addr + 1, value)

    # video
    def screen_rgb(self):
        vmode, vres = self.io[0x98], self.io[0x99]
        if vmode != 0x80 or vres != 0x3E:
            raise RuntimeError(f"unsupported video mode VMODE=${vmode:02X} VRES=${vres:02X}")
        start = (self.io[0x9D] << 11) | (self.io[0x9E] << 3)
        lut = []
        for p in self.palette:
            r = ((p >> 4) & 2) | ((p >> 2) & 1)
            g = ((p >> 3) & 2) | ((p >> 1) & 1)
            b = ((p >> 2) & 2) | (p & 1)
            lut.append((r * 85, g * 85, b * 85))
        pixels = []
        for y in range(200):
            row = start + y * 160
            for x in range(160):
                byte = self.ram[(row + x) & 0x7FFFF]
                pixels.append(lut[byte >> 4])
                pixels.append(lut[byte & 0x0F])
        return pixels


class SimConfig(BaseConfig):
    RAM_START, RAM_END, ROM_START, ROM_END = 0, 0xFFFF, 0x10000, 0x10000


class Sim:
    def __init__(self, machine):
        self.m = machine
        self.cpu = CPU(machine, SimConfig({"verbosity": None, "trace": None}))
        self.frame = 0
        self.next_vsync = CYCLES_PER_FRAME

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
        cpu.E = 1
        cpu.push_irq_registers()
        cpu.I = 1
        cpu.program_counter.set(self.m.read_word(0xFFF8))

    def run_frames(self, frames, max_cycles_per_frame=None):
        cpu, m = self.cpu, self.m
        target = self.frame + frames
        while self.frame < target:
            while cpu.cycles < self.next_vsync:
                cpu.get_and_call_next_op()
                if m.irq_pending & m.irq_mask and m.init0 & 0x20 and not cpu.I:
                    self.take_irq()
            self.next_vsync += CYCLES_PER_FRAME
            self.frame += 1
            m.irq_pending |= 0x08


def save_png(machine, path, scale=2):
    from PIL import Image
    img = Image.new("RGB", (320, 200))
    img.putdata(machine.screen_rgb())
    img = img.resize((320 * scale, 200 * scale * 2 // 2), Image.NEAREST)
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
