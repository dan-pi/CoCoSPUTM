#!/usr/bin/env python3
"""Saved games in diskio_coco.c, run on the 6809 in the headless harness, with
the floppy replaced by a byte array that can be made to fail. Needs no game
data:

    make -f Makefile.coco3 GAME=mm BUILD=<dir> <dir>/m5/eng-mm/img/images.json
    SPUTM_BUILD=<dir> GAME=mm python3 tests/coco3/test_save.py

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import os
import random
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "coco3"))
import simengine  # noqa: E402

STOP, STACK, SRC, DST = 0x0100, 0x05F0, 0xC000, 0xA000


class Save:
    def __init__(self):
        blank = os.path.join(simengine.BUILD, "img", "_blank")
        open(blank, "wb").close()
        self.e = simengine.Engine([blank])
        self.m, self.cpu, self.sym = self.e.m, self.e.sim.cpu, self.e.sym
        self.disk = bytearray(1440 * 256)
        self.prompts, self.writes, self.fail_write, self.fail_reads = [], 0, None, {}
        self.hooks = {self.sym["_fdc_read"]: self.read, self.sym["_fdc_write"]: self.write,
                      self.sym["_fdc_motor_off"]: lambda: self.ret(0),
                      self.sym["_engine_prompt_far"]: self.prompt}
        self.m.write_byte(self.sym["_gamedisk_current"], 0xFF)     # the save disk is in

    def arg(self, k):
        return self.m.read_word(self.cpu.system_stack_pointer.value + 2 + 2 * k)

    def ret(self, value):
        self.e.ret(value)

    def transfer(self):
        track, side, sector, block = (self.arg(k) & 0xFF for k in range(4))
        index = (track * 2 + side) * 18 + sector - 1
        return index, block * 0x2000 + self.arg(4)

    def read(self):
        index, at = self.transfer()
        if self.fail_reads.get(index, 0):
            self.fail_reads[index] -= 1
            return self.ret(1)
        self.m.ram[at:at + 256] = self.disk[index * 256:index * 256 + 256]
        self.ret(0)

    def write(self):
        index, at = self.transfer()
        self.writes += 1
        if self.writes == self.fail_write:
            return self.ret(1)
        self.disk[index * 256:index * 256 + 256] = bytes(self.m.ram[at:at + 256])
        self.ret(0)

    def prompt(self):
        a, s = self.arg(0), ""
        while self.m.read_byte(a):
            s += chr(self.m.read_byte(a))
            a += 1
        self.prompts.append(s)
        self.ret(0)

    def call(self, name, *args):
        sp = STACK - 2 * len(args) - 2
        self.m.write_word(sp, STOP)
        for k, v in enumerate(args):
            self.m.write_word(sp + 2 + 2 * k, v)
        self.cpu.system_stack_pointer.set(sp)
        self.cpu.program_counter.set(self.sym[name + "_far"])
        for _ in range(20_000_000):
            pc = self.cpu.program_counter.value
            if pc == STOP:
                return self.cpu.accu_d.value
            if pc in self.hooks:
                self.hooks[pc]()
            else:
                self.e.sim.step()
        raise AssertionError(name + " did not return")

    def put(self, at, data):
        for i, b in enumerate(data):
            self.m.write_byte(at + i, b)

    def save(self, slot, data, fail_write=None):
        self.writes, self.fail_write = 0, fail_write
        self.m.write_byte(self.sym["_diskio_save_slot"], slot)
        self.call("_diskio_open_for_writing")
        for off in range(0, len(data), 700):     # (through a buffer: RAM is small)
            self.put(SRC, data[off:off + 700])
            self.call("_diskio_write", SRC, len(data[off:off + 700]))
        self.call("_diskio_close_for_writing", SRC, 0)
        self.fail_write = None

    def load(self, slot, glitch=False):
        self.put(SRC - 16, b"MM.SAV.%c\0" % (48 + slot))
        self.call("_diskio_open_for_reading", SRC - 16, 0)
        got = bytearray()

        def take(n):
            self.call("_diskio_read", DST, n)
            got.extend(self.m.read_byte(DST + i) for i in range(n))

        take(8)
        if self.call("_diskio_verify_save") & 0xFF:
            return None
        length = self.m.read_word(self.sym["_s_len"])
        if glitch:                      # one read fails after the check
            area = self.m.read_byte(self.sym["_s_area"])
            base = area * 96 + 2 if area < 14 else 1 + 14 * 96
            self.fail_reads = {base + 2: 1}
        while len(got) < length:
            take(min(700, length - len(got)))
        return bytes(got)


def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok:
        check.failed = True


def main():
    rng = random.Random(1)
    s = Save()
    data = lambda n=3000: bytes(rng.randrange(256) for _ in range(n))
    a, b = data(), data()
    s.save(1, a)
    check(s.load(1) == a and not s.prompts, "a save loads back")
    s.save(1, b)
    check(s.load(1) == b, "saving over it")
    for n in (1, 5, s.writes):          # first, middle and the header's write
        s.prompts = []
        s.save(1, a, fail_write=n)
        check(s.load(1) == b and len(s.prompts) == 1, "write %d fails: the old save stays" % n)
    s.prompts = []
    check(s.load(1, glitch=True) == b and s.prompts == ["Save disk error. Press a key"],
          "a passing read error is retried, not loaded as zeros")
    bad = bytes(s.disk)
    at = s.disk.find(b[512:768])
    s.disk[at + 9] ^= 1
    check(s.load(1) is None, "a changed byte is rejected")
    s.disk[:] = bad
    s.fail_reads = {at // 256: 99}
    check(s.load(1) is None, "an unreadable sector is rejected")
    s.fail_reads = {}
    old = data(1000)                    # as written before: own slot, no sum
    s.disk[(1 + 3 * 96) * 256:(1 + 3 * 96) * 256 + 9] = b"SAVE" + bytes([3, 232, 0, 0, 0])
    s.disk[(2 + 3 * 96) * 256:(2 + 3 * 96) * 256 + 1000] = old
    check(s.load(3) == old, "a save from the old format loads")
    kept = {1: b, 3: old}
    for i in range(30):
        slot = rng.randrange(14)
        kept[slot] = data(rng.randrange(100, 1200))
        s.save(slot, kept[slot])
    for slot in range(14):
        if slot not in kept:
            kept[slot] = data(400)
            s.save(slot, kept[slot])
    for i in range(6):
        slot = rng.randrange(14)
        kept[slot] = data(600)
        s.save(slot, kept[slot])
    check(all(s.load(k) == v for k, v in kept.items()), "all 14 slots full and rewritten: none disturbed")
    big = data(95 * 256)
    s.save(5, big)
    check(s.load(5) == big, "a save of the largest size")
    sys.exit(1 if getattr(check, "failed", False) else 0)


if __name__ == "__main__":
    main()
