#!/usr/bin/env python3
"""Run the SPUTM-CoCo engine in the headless harness (milestone M5).

Loads the engine images straight into memory (as the loader would), starts
the engine, and stands in for the floppy controller: a call to
fdc_read_run is answered from the disk images directly, and when the
engine asks for another disk the image is switched. Everything else is the
engine's own code, so this is a quick way to see what the scripts do, with
any amount of tracing.

    simengine.py DISK1.DSK [DISK2.DSK ...] [--frames N] [--png OUT.png]
                 [--rooms] [--trace-far]

Needs build/coco3/m5 (make m5disks) built with CPU=6809: the harness emulates a 6809
(set SPUTM_BUILD if that build is in another folder).

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import argparse
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coco3sim  # noqa: E402

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
BUILD = os.path.join(ROOT, os.environ.get("SPUTM_BUILD", os.path.join("build", "coco3")), "m5",
                     "eng-" + os.environ.get("GAME", "zak"))
JVC_HEADER = 0          # mkdsk writes headerless 18-sector images


def load_symbols():
    syms = {}
    for line in open(os.path.join(BUILD, "engine.map")):
        m = re.search(r"Symbol: (\S+) \((\S+)\) = ([0-9A-F]{4})", line)
        if m:
            syms.setdefault(m.group(1), int(m.group(3), 16))
    return syms


class Engine:
    def __init__(self, disks):
        self.disks = [open(p, "rb").read() for p in disks]
        self.current = 0
        self.sym = load_symbols()
        self.m = coco3sim.Machine()
        self.sim = coco3sim.Sim(self.m)
        self.sim.boot_like_disk_basic()
        img = json.load(open(os.path.join(BUILD, "img", "images.json")))
        for it in img["images"]:
            data = open(it["file"], "rb").read()
            a = it["block"] * 0x2000
            self.m.ram[a:a + len(data)] = data
        self.m.init0 = 0x4C
        self.m.mmu = [0x39, 0x38, 0x3A, 0x3B, 0x35, 0x36, 0x37, 0x3F]
        self.sim.start(img["entry"], 0x0600)
        self.sim.cpu.set_cc(0x50)
        self.hooks = {self.sym["_fdc_read_run"]: self.fdc_read_run,
                      self.sym["_fdc_init"]: self.ret_void,
                      self.sym["_fdc_motor_off"]: self.ret_void}
        self.reads = 0

    # -- floppy stand-in ---------------------------------------------------
    def sector(self, track, side, sector):
        d = self.disks[self.current]
        off = len(d) % 256 + ((track * 2 + side) * 18 + sector - 1) * 256
        return d[off:off + 256]

    def ret(self, value):
        cpu = self.sim.cpu
        sp = cpu.system_stack_pointer.value
        pc = self.m.read_word(sp)
        cpu.system_stack_pointer.set(sp + 2)
        cpu.accu_d.set(value)
        cpu.program_counter.set(pc)

    def ret_void(self):
        self.ret(0)

    def fdc_read_run(self):
        m = self.m
        sp = self.sim.cpu.system_stack_pointer.value
        arg = lambda k: m.read_byte(sp + 3 + 2 * k)
        track, side, sector, count, block = arg(0), arg(1), arg(2), arg(3), arg(4)
        offset = m.read_word(sp + 12)
        for i in range(count):
            data = self.sector(track, side, sector + i)
            dest = block * 0x2000 + offset + i * 256
            m.ram[dest:dest + 256] = data
        self.reads += count
        self.ret(0)

    # -- running -----------------------------------------------------------
    def byte(self, name, off=0):
        return self.m.read_byte(self.sym[name] + off)

    def run_frames(self, frames, on_frame=None):
        sim, m, cpu = self.sim, self.m, self.sim.cpu
        target = sim.frame + frames
        wanted_at = self.sym["_gamedisk_wanted"]
        key_at = self.sym["_input_key_pressed"]
        while sim.frame < target:
            while cpu.cycles < sim.next_vsync:
                pc = cpu.program_counter.value
                hook = self.hooks.get(pc)
                if hook and (pc >= 0x6000 or pc < 0x2000):
                    hook()
                    cpu.cycles += 200
                    continue
                sim.step()
                if m.firq_pending & m.firq_mask and m.init0 & 0x10 and not cpu.F:
                    sim.take_firq()
                elif m.irq_pending & m.irq_mask & 0x08 and m.init0 & 0x20 and not cpu.I:
                    sim.take_irq()
            sim.next_vsync += coco3sim.CYCLES_PER_FRAME
            sim.frame += 1
            m.irq_pending |= 0x08
            w = m.read_byte(wanted_at)
            if w and w <= len(self.disks):
                self.current = w - 1          # "insert" it and press ENTER
                m.write_byte(key_at, 13)
            if on_frame:
                if on_frame(self) is False:
                    return


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("disks", nargs="+")
    ap.add_argument("--frames", type=int, default=600)
    ap.add_argument("--png")
    ap.add_argument("--guard", metavar="ENG", help="check bank switching (bankguard.py); the build's m5/eng-GAME")
    a = ap.parse_args()
    e = Engine(a.disks)
    guard = None
    if a.guard:
        import bankguard
        guard = bankguard.Guard(a.guard, e)
    # VAR_ROOM (4) follows the object table: 1000 entries for v3/v4, else 780
    objects = 1000 if os.environ.get("GAME", "zak") in ("loom", "indy3", "monkey") else 780
    room_at = e.sym["_vm_state"] + objects + 4
    state = {"room": -1}

    def watch(eng):
        r = eng.m.read_byte(room_at)
        err = eng.byte("_engine_error")
        if r != state["room"]:
            state["room"] = r
            print(f"frame {eng.sim.frame}: room {r}")
        if err:
            print(f"frame {eng.sim.frame}: engine error {err}")
            return False
        return True

    e.run_frames(a.frames, watch)
    if guard:
        print(f"bank guard: nothing wrong seen; stack down to ${guard.low_sp:04X}")
    print(f"stopped at frame {e.sim.frame}, pc ${e.sim.cpu.program_counter.value:04X}, "
          f"stage {e.byte('_engine_stage')}, {e.reads} sectors read")
    if a.png:
        coco3sim.save_png(e.m, a.png)
    return 0


if __name__ == "__main__":
    sys.exit(main())
