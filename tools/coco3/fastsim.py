#!/usr/bin/env python3
# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Play a built CoCoSPUTM game without a CoCo, hundreds of times faster than
simengine.py: the same harness with its 6809 and GIME in C (fastsim.c).

As simengine.py, it loads the engine's images straight into memory and stands
in for the floppy controller, so disks take no time: rooms come up sooner than
on a CoCo. It is built with the C compiler ($CC, or cc) when first used, into
build/fastsim.

    GAME=monkey SPUTM_BUILD=build/pass tools/coco3/fastsim.py \\
        build/pass/m5/monkey/lfl-disk-*.dsk \\
        --run 4800 --click 40,27 --run 9000 --every 500 --sheet indy.png

The steps are done in the order given:
    --run N         run N frames (60 a second)
    --click X,Y     move the cursor there and press the button
    --cursor X,Y    move the cursor there
    --key K         press a key: one character, or a code (27, 0x90: F1)
    --png FILE      save the screen
    --every N       from here on, keep a picture every N frames for --sheet
    --sheet FILE    save the kept pictures as one, with frame and room numbers
    --save FILE     save the whole machine
    --load FILE     put it back (into the same build only: it holds its code)

From Python, FastEngine has the same steps as methods, the engine's symbols
(byte, put), hooks at any address, and watch() for who writes to a piece of
RAM. Build with CPU=6809, or as usual: only the 6809 paths run.
"""

import argparse
import ctypes as ct
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coco3sim  # noqa: E402
import simengine  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
SAVE_DRIVE_TRACKS = 35


class Machine(ct.Structure):
    """fastsim.c's M."""
    _fields_ = [
        ("ram", ct.c_uint8 * (512 * 1024)), ("mmu", ct.c_uint8 * 8), ("io", ct.c_uint8 * 256),
        ("cyc", ct.c_int64), ("next_vsync", ct.c_int64), ("ssc_until", ct.c_int64),
        ("frame", ct.c_int64), ("tv", ct.c_int), ("tc", ct.c_int), ("slow", ct.c_int),
        ("pc", ct.c_uint16), ("x", ct.c_uint16), ("y", ct.c_uint16), ("u", ct.c_uint16),
        ("s", ct.c_uint16), ("a", ct.c_uint8), ("b", ct.c_uint8), ("dp", ct.c_uint8),
        ("cc", ct.c_uint8), ("init0", ct.c_uint8), ("irqm", ct.c_uint8), ("irqp", ct.c_uint8),
        ("firqm", ct.c_uint8), ("firqp", ct.c_uint8), ("fast", ct.c_uint8),
        ("pal", ct.c_uint8 * 16), ("keys", ct.c_uint8 * 8), ("buttons", ct.c_uint8),
        ("an", ct.c_uint8 * 4), ("bad", ct.c_int),
        ("w", ct.c_uint16), ("md", ct.c_uint8), ("cpu6309", ct.c_uint8)]


def load_core():
    """The C core, compiled if it isn't or is out of date."""
    source = os.path.join(HERE, "fastsim.c")
    out = os.path.join(HERE, "..", "..", "build", "fastsim")
    lib = os.path.join(out, "fastsim.so")
    if not os.path.exists(lib) or os.path.getmtime(lib) < os.path.getmtime(source):
        os.makedirs(out, exist_ok=True)
        subprocess.check_call([os.environ.get("CC", "cc"), "-O3", "-shared", "-fPIC",
                               "-o", lib, source])
    core = ct.CDLL(os.path.abspath(lib))
    core.fs_machine.restype = ct.POINTER(Machine)
    core.fs_hooks.restype = ct.POINTER(ct.c_uint8 * 65536)
    core.fs_cycles.restype = ct.POINTER(ct.c_int * 768)
    core.fs_writes.restype = ct.POINTER(ct.c_uint32 * 3 * 4096)
    for f in (core.fs_profile, core.fs_profile_all, core.fs_profile_calls):
        f.restype = ct.POINTER(ct.c_uint32 * 0x100000)
    core.fs_hoff.restype = ct.POINTER(ct.c_int64 * 320 * 2)
    core.fs_watch.argtypes = [ct.c_uint32, ct.c_uint32]
    core.fs_midi_log.restype = ct.POINTER(ct.c_uint32 * 65536)
    core.fs_fm_log.restype = ct.POINTER(ct.c_uint32 * 2 * (1 << 20))
    core.fs_ssc_log.restype = ct.POINTER(ct.c_uint32 * 2 * (1 << 18))
    core.fs_gmc_log.restype = ct.POINTER(ct.c_uint32 * 2 * (1 << 18))
    if core.fs_size() != ct.sizeof(Machine):
        raise RuntimeError("fastsim.py's Machine is not fastsim.c's")
    return core


def set_cycles(core, opcode_dict):
    """The opcodes there are, and coco3sim.py's cycles for them."""
    table = core.fs_cycles().contents
    for op, value in opcode_dict.items():
        page = {0: 0, 0x10: 1, 0x11: 2}[op >> 8]
        table[page * 256 + (op & 0xFF)] = coco3sim.BASE_FIX.get(op) or value[0]


class FastEngine:
    """The engine of the build SPUTM_BUILD and GAME name (one at a time: the
    core has one machine). `save_disk`: an RS-DOS disk image (a bytearray, or
    None) given to the engine when it asks for the save disk. `midi`: with a
    MIDI Maestro (midi_bytes: what was sent to it). `fm`: with a SuperSprite
    FM+ (1) or an OPL2 (2) (fm_writes)."""

    def __init__(self, disks, save_disk=None, midi=False, fm=0, pal=False, sid=False,
                 cpu6309=None, gmc=False, fdc_timing=False, fdc_step_ms=6, fdc_fail_once=False):
        if cpu6309 is None:
            cpu6309 = os.environ.get("FASTSIM_6309", "0") == "1"
        self.core = load_core()
        self.core.fs_pal(int(pal))
        self.core.fs_sid(int(sid))
        self.core.fs_midi(int(midi))
        self.core.fs_fm(int(fm))
        self.core.fs_gmc(int(gmc))
        self.pal = pal
        self.fdc_timing = fdc_timing
        self.fdc_step_ms = fdc_step_ms
        self.fdc_fail_once = fdc_fail_once
        self.fdc_track = 0
        self.fdc_ms = 0.0
        engine = simengine.Engine(disks)           # (the images, in place)
        self.disks, self.sym = engine.disks, engine.sym
        self.current = self.reads = 0
        self.save_disk, self.save_in = save_disk, False
        self.pictures, self.every = [], 0
        set_cycles(self.core, engine.sim.cpu.opcode_dict)
        m = self.m = self.core.fs_machine().contents
        cpu = engine.sim.cpu
        ct.memset(ct.byref(m), 0, ct.sizeof(m))
        self.core.fs_cpu6309(int(cpu6309))
        ct.memmove(m.ram, bytes(engine.m.ram), len(m.ram))
        m.mmu[:] = engine.m.mmu
        m.io[:] = list(engine.m.io)
        m.init0, m.cc = engine.m.init0, 0x50
        m.pc, m.s = cpu.program_counter.value, cpu.system_stack_pointer.value
        m.x, m.y, m.u = cpu.index_x.value, cpu.index_y.value, cpu.user_stack_pointer.value
        m.an[:] = [32] * 4                         # the joysticks centred
        m.next_vsync = coco3sim.CYCLES_PER_FRAME
        self.bank_blocks = self._bank_blocks()
        ct.memset(self.core.fs_hooks().contents, 0, 65536)
        self.hooks = {}
        self.hook("_fdc_read_run", self._read_run)
        if "_sdc_read_run" in self.sym:
            self.hook("_sdc_read_run", self._sdc_read_run)
        self.hook("_fdc_init", lambda: self.ret(0))
        self.hook("_fdc_motor_off", lambda: self.ret(0))
        if save_disk is not None:
            self.hook("_fdc_read", lambda: self._save_sector(False))
            self.hook("_fdc_write", lambda: self._save_sector(True))
            self.hook("_engine_prompt_far", self._prompt)

    @staticmethod
    def _bank_blocks():
        import json
        with open(os.path.join(simengine.BUILD, "img", "images.json")) as f:
            images = json.load(f)["images"]
        return {int(os.path.basename(i["file"])[4]): i["block"] for i in images
                if os.path.basename(i["file"]).startswith("bank")}

    # -- memory and symbols ------------------------------------------------
    def phys(self, address):
        """Where a CPU address is in RAM, as mapped now."""
        if 0xFE00 <= address < 0xFF00:
            return 0x7E000 + (address & 0x1FFF)
        return self.m.mmu[address >> 13] * 0x2000 + (address & 0x1FFF)

    def read(self, address):
        return self.m.ram[self.phys(address)]

    def read_word(self, address):
        return self.read(address) << 8 | self.read(address + 1)

    def at(self, name, bank=None, off=0):
        """Where a symbol is in RAM, whatever is mapped (one in a code bank
        needs its bank's number)."""
        a = self.sym[name] + off
        if a < 0x2000:
            return 0x39 * 0x2000 + a
        if a < 0x6000:
            return self.bank_blocks[bank] * 0x2000 + a - 0x2000
        return (0x3B if a < 0x8000 else 0x3F) * 0x2000 + a % 0x2000

    def byte(self, name, off=0, bank=None):
        return self.m.ram[self.at(name, bank, off)]

    def put(self, name, value, off=0, bank=None):
        self.m.ram[self.at(name, bank, off)] = value

    def variable(self, n):
        """A script variable (0-255), after the VM's object table."""
        objects = 1000 if os.environ.get("GAME", "zak") in ("loom", "indy3", "monkey") else 780
        a = self.at("_vm_state", off=objects)
        return self.m.ram[a + n] | self.m.ram[a + 256 + n] << 8

    # -- hooks -------------------------------------------------------------
    def hook(self, where, function, bank=None):
        """Call function() before the instruction at a symbol or address; it
        returns False for the engine to go on there, or has called ret(). In
        a code bank, give the bank."""
        a = self.sym[where] if isinstance(where, str) else where
        self.hooks[a] = function
        self.core.fs_hooks().contents[a] = self.bank_blocks[bank] if bank is not None else 1

    def argument(self, n):
        """At a hook on a function's first instruction: its nth argument."""
        return self.read_word(self.m.s + 2 + 2 * n)

    def ret(self, value):
        """Return from the function hooked, with a value."""
        m = self.m
        m.pc = self.read_word(m.s)
        m.s += 2
        m.a, m.b = value >> 8, value & 0xFF
        m.cyc += 200

    def watch(self, start, end):
        """Note the writes to RAM start..end-1 from now on (4,096 at most)."""
        self.core.fs_watch(start, end)

    def writes(self):
        """[(pc, code block, RAM address, value)] since watch()."""
        w = self.core.fs_writes().contents
        return [(w[i][0] & 0xFFFF, w[i][0] >> 16, w[i][1], w[i][2])
                for i in range(self.core.fs_watched())]

    def midi_bytes(self):
        """[(frame, byte)] sent to the MIDI Maestro (the last 65,536)."""
        n, log = self.core.fs_midi_count(), self.core.fs_midi_log().contents
        return [(log[i & 65535] >> 8, log[i & 65535] & 0xFF) for i in range(max(0, n - 65536), n)]

    def fm_writes(self):
        """[(frame, register, value)] written to the FM chip (the last 1M)."""
        n, log = self.core.fs_fm_count(), self.core.fs_fm_log().contents
        return [(log[i & 0xFFFFF][0], log[i & 0xFFFFF][1] >> 8, log[i & 0xFFFFF][1] & 0xFF)
                for i in range(max(0, n - (1 << 20)), n)]

    def ssc_writes(self):
        """[(frame, byte)] written to the Speech/Sound Cartridge $FF7E."""
        n, log = self.core.fs_ssc_count(), self.core.fs_ssc_log().contents
        return [(log[i & 0x3FFFF][0], log[i & 0x3FFFF][1] & 0xFF)
                for i in range(max(0, n - (1 << 18)), n)]

    def gmc_writes(self):
        """[(frame, byte)] written to the Games Master Cartridge $FF41."""
        n, log = self.core.fs_gmc_count(), self.core.fs_gmc_log().contents
        return [(log[i & 0x3FFFF][0], log[i & 0x3FFFF][1] & 0xFF)
                for i in range(max(0, n - (1 << 18)), n)]

    def split_lines(self):
        """({line: times} the picture's sideways offset came on, the same for off): picture() has
        them where they should be, a monitor where they are."""
        off, on = self.core.fs_hoff().contents
        return {k: n for k, n in enumerate(on) if n}, {k: n for k, n in enumerate(off) if n}

    # -- the floppy ----------------------------------------------------------
    def _advance_fdc_time(self, track, count):
        ms = 100.0 + count * (200.0 / 18.0)  # ~1/2 rev latency + sector transfer (300 RPM)
        if track != self.fdc_track:
            ms += abs(track - self.fdc_track) * self.fdc_step_ms + 15.0
            self.fdc_track = track
        self.fdc_ms += ms
        cpf = 114 * 312 if self.pal else coco3sim.CYCLES_PER_FRAME
        self.m.cyc += int(ms * 1789.773)
        if self.m.cyc >= self.m.next_vsync:
            frames = (self.m.cyc - self.m.next_vsync) // cpf + 1
            self.m.frame += frames
            self.m.next_vsync += frames * cpf

    def _read_run(self):
        track, side, sector, count, block = (self.argument(k) & 0xFF for k in range(5))
        if self.fdc_fail_once:
            self.fdc_fail_once = False
            self.fdc_step_ms = 30
            if self.fdc_timing:
                self._advance_fdc_time(0, 1)
            self.fdc_track = 0
            return self.ret(0x10)
        disk = self.disks[self.current]
        at = len(disk) % 256 + ((track * 2 + side) * 18 + sector - 1) * 256
        data = disk[at:at + count * 256].ljust(count * 256, b"\0")
        ct.memmove(ct.addressof(self.m.ram) + block * 0x2000 + self.argument(5), data, len(data))
        self.reads += count
        if self.fdc_timing:
            self._advance_fdc_time(track, count)
        self.ret(0)

    def _sdc_read_run(self):
        lsn = ((self.argument(1) & 0xFF) << 16) | (self.argument(0) & 0xFFFF)
        count, block = self.argument(2) & 0xFF, self.argument(3) & 0xFF
        disk = self.disks[0]
        at = len(disk) % 256 + lsn * 256
        data = disk[at:at + count * 256].ljust(count * 256, b"\0")
        ct.memmove(ct.addressof(self.m.ram) + block * 0x2000 + self.argument(4), data, len(data))
        self.reads += count
        self.ret(0)

    def _save_sector(self, write):
        if not self.save_in:
            return False                           # a game disk: the engine's own way
        track, side, sector, block = (self.argument(k) & 0xFF for k in range(4))
        if side or track >= SAVE_DRIVE_TRACKS:
            return self.ret(0x10)
        at, ram = (track * 18 + sector - 1) * 256, block * 0x2000 + self.argument(4)
        if write:
            self.save_disk[at:at + 256] = bytes(self.m.ram[ram:ram + 256])
        else:
            self.m.ram[ram:ram + 256] = list(self.save_disk[at:at + 256])
        self.ret(0)

    def _prompt(self):
        a, text = self.argument(0), bytearray()
        while self.read(a):
            text.append(self.read(a))
            a += 1
        self.save_in = b"save disk" in text
        self.ret(0)

    # -- running -------------------------------------------------------------
    def frame(self):
        """One frame; the disk the engine asks for is put in."""
        skip = 0
        while True:
            why = self.core.fs_run(skip)
            if why == 1:
                break
            if why == 3:
                raise RuntimeError(f"no such opcode (${self.m.bad:X}) at ${self.m.pc:04X}, "
                                   f"code block ${self.m.mmu[1]:02X}")
            skip = self.hooks[self.m.pc]() is False
        wanted = self.byte("_gamedisk_wanted")
        if wanted and wanted <= len(self.disks):
            self.current, self.save_in = wanted - 1, False
            self.key(13)
            self.answered = True
        elif getattr(self, "answered", False):
            self.answered = False
            if self.byte("_input_key_pressed") == 13:
                self.key(0)                      # (one too many: not a key for the game)
        error = self.byte("_engine_error")
        if error:
            raise RuntimeError(f"engine error {error} at frame {self.m.frame}")

    def run(self, frames):
        for _ in range(frames):
            self.frame()
            if self.every and self.m.frame % self.every == 0:
                self.keep()

    def key(self, code):
        self.put("_input_key_pressed", code if isinstance(code, int) else ord(code))

    def cursor(self, x, y):
        self.put("_input_cursor_x", x >> 8)
        self.put("_input_cursor_x", x & 0xFF, 1)
        self.put("_input_cursor_y", y)

    def click(self, x, y):
        self.cursor(x, y)
        self.run(12)
        self.cursor(x, y)
        self.m.buttons = 1
        self.run(6)
        self.m.buttons = 0

    def snapshot(self):
        return bytes(self.m), self.current

    def restore(self, snapshot):
        ct.memmove(ct.byref(self.m), snapshot[0], len(snapshot[0]))
        self.current = snapshot[1]

    # -- pictures ------------------------------------------------------------
    def picture(self):
        """The screen as the monitor shows it: the picture's rows at the split
        scroll's offset (sound_firq.asm), the text's at none."""
        from PIL import Image
        io, m = self.m.io, self.m
        ram = bytes(m.ram)
        start = io[0x9D] << 11 | io[0x9E] << 3
        lut = [tuple(85 * ((p >> k + 2 & 2) | (p >> k & 1)) for k in (2, 1, 0)) for p in m.pal]
        first = rows = offset = 0
        if "_split_row0" in self.sym:
            first, rows = self.byte("_split_row0"), self.byte("_split_rows")
            offset = (self.byte("_split_hoff") & 0x7F) * 2
        height = 225 if io[0x99] == 0x7E else 200
        lead = 1 if height == 225 else 0           # (memmap.h: SCREEN_LEAD)
        pixels = []
        for y in range(height):
            row = start + y * 256
            shift = offset if first + lead <= y < first + lead + rows else 0
            for x in range(160):
                byte = ram[row + (x + shift & 0xFF)]
                pixels += (lut[byte >> 4], lut[byte & 0x0F])
        image = Image.new("RGB", (320, height))
        image.putdata(pixels)
        return image

    def keep(self, note=""):
        self.pictures.append((f"{self.m.frame}: room {self.variable(4)} {note}", self.picture()))

    def sheet(self, path, columns=4):
        """The kept pictures as one."""
        from PIL import Image, ImageDraw
        if not self.pictures:
            return
        w, h = 324, self.pictures[0][1].height + 16
        rows = (len(self.pictures) + columns - 1) // columns
        out = Image.new("RGB", (columns * w, rows * h), (60, 60, 60))
        draw = ImageDraw.Draw(out)
        for i, (text, image) in enumerate(self.pictures):
            x, y = i % columns * w, i // columns * h
            draw.text((x + 2, y), text, fill=(255, 255, 0))
            out.paste(image, (x, y + 12))
        out.save(path)
        self.pictures = []


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("disks", nargs="+")

    class Step(argparse.Action):
        def __call__(self, parser, args, value, option=None):
            args.steps.append((option[2:], value))

    ap.add_argument("--6309", dest="cpu6309", action="store_true", help="emulate an HD6309")
    ap.add_argument("--gmc", action="store_true", help="fit a Games Master Cartridge")
    ap.add_argument("--fm", type=int, default=0, help="fit SuperSprite FM+ (1) or OPL2 (2)")
    ap.add_argument("--fdc-timing", action="store_true", help="simulate realistic floppy seek/transfer delays")
    ap.add_argument("--wav", help="render logged audio to a WAV file at exit")
    ap.set_defaults(steps=[])
    for name in ("run", "click", "cursor", "key", "png", "every", "sheet", "save", "load"):
        ap.add_argument("--" + name, action=Step)
    a = ap.parse_args()
    e = FastEngine(a.disks, cpu6309=a.cpu6309, gmc=a.gmc, fm=a.fm, fdc_timing=a.fdc_timing)
    try:
        for name, value in a.steps:
            if name in ("click", "cursor"):
                getattr(e, name)(*(int(v) for v in value.split(",")))
            elif name == "run":
                e.run(int(value))
            elif name == "every":
                e.every = int(value)
            elif name == "key":
                e.key(value if len(value) == 1 else int(value, 0))
            elif name == "png":
                e.picture().save(value)
            elif name == "sheet":
                e.sheet(value)
            elif name == "save":
                with open(value, "wb") as f:
                    f.write(bytes([e.current]) + bytes(e.m))
            elif name == "load":
                with open(value, "rb") as f:
                    data = f.read()
                e.restore((data[1:], data[0]))
    except RuntimeError as error:
        print(error)
        return 1
    if a.wav:
        import audiowav
        if a.gmc:
            audiowav.render_gmc(e.gmc_writes(), a.wav)
        elif a.fm == 1:
            audiowav.render_ym2413(e.fm_writes(), a.wav)
        elif a.fm == 2:
            audiowav.render_opl2(e.fm_writes(), a.wav)
        else:
            audiowav.render_ssc(e.ssc_writes(), a.wav)
    print(f"frame {e.m.frame}, room {e.variable(4)}, {e.reads} sectors read")
    return 0


if __name__ == "__main__":
    sys.exit(main())
