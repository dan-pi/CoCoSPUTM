#!/usr/bin/env python3
"""The disk cache in diskio_coco.c, run on the 6809 in the headless harness on
a 512K and on a 2MB machine. Needs no game data:

    make -f Makefile.coco3 GAME=mm BUILD=<dir> <dir>/m5/eng-mm/img/images.json
    SPUTM_BUILD=<dir> GAME=mm python3 tests/coco3/test_cache.py

(GAME=zak or mm: the v2 layout, with the cache in code bank 2.)

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "coco3"))
import coco3sim   # noqa: E402
import simengine  # noqa: E402

STOP, STACK = 0x0100, 0x05F0
BANK2 = 0x1C                    # first block of the bank diskio_coco.c is in
SRC_BLK, DST_BLK = 0x22, 0x24   # heap blocks
SLOTS = 128                     # CACHE_SLOTS


class Big(coco3sim.Machine):
    """2MB: the MMU registers take 8-bit block numbers."""

    def __init__(self):
        super().__init__()
        self.ram = bytearray(2048 * 1024)

    def phys(self, addr):
        if 0xFE00 <= addr <= 0xFEFF and self.init0 & 0x08:
            return 0x3F * 0x2000 + (addr & 0x1FFF)
        slot = addr >> 13
        block = self.mmu[slot] if self.init0 & 0x40 else coco3sim.BOOT_MAP[slot]
        return block * 0x2000 + (addr & 0x1FFF)

    def write_byte(self, addr, value):
        if 0xFFA0 <= addr & 0xFFFF <= 0xFFA7:
            self.mmu[(addr & 0xFFFF) - 0xFFA0] = value & 0xFF
            return
        super().write_byte(addr, value)


class Cache:
    def __init__(self, machine):
        blank = os.path.join(simengine.BUILD, "img", "_blank")
        open(blank, "wb").close()
        plain = coco3sim.Machine
        coco3sim.Machine = machine
        try:
            self.e = simengine.Engine([blank])
        finally:
            coco3sim.Machine = plain
        self.m, self.cpu, self.sym = self.e.m, self.e.sim.cpu, self.e.sym
        self.m.write_byte(self.sym["_bank_current"], BANK2)
        self.m.mmu[1], self.m.mmu[2] = BANK2, BANK2 + 1

    def call(self, name, *args):
        sp = STACK - 2 * len(args) - 2
        self.m.write_word(sp, STOP)
        for k, v in enumerate(args):
            self.m.write_word(sp + 2 + 2 * k, v)
        self.cpu.system_stack_pointer.set(sp)
        self.cpu.program_counter.set(self.sym[name])
        for _ in range(2_000_000):
            if self.cpu.program_counter.value == STOP:
                return self.cpu.accu_d.value
            self.e.sim.step()
        raise AssertionError(name + " did not return")

    def data(self, entry, length):
        return bytes((entry * 7 + i + (i >> 8)) & 0xFF for i in range(length))

    def put(self, entry, length):
        at = SRC_BLK * 0x2000
        self.m.ram[at:at + length] = self.data(entry, length)
        self.call("_cache_put", entry, SRC_BLK, 0, length)

    def get(self, entry, length):
        """True if `entry` is cached and comes back unchanged."""
        slot = self.call("_cache_find", entry) & 0xFF
        if slot == 0xFF:
            return False
        page = self.m.read_word(self.sym["_c_page"] + 2 * slot)
        at = DST_BLK * 0x2000
        self.m.ram[at:at + length] = bytes(length)
        self.call("_copy_pages", 1, page, DST_BLK, 0, length)
        assert bytes(self.m.ram[at:at + length]) == self.data(entry, length), f"entry {entry} changed"
        return True


def main():
    for name, machine, extra in (("512K", coco3sim.Machine, 0), ("2MB", Big, 192)):
        # many small resources: the slot count is the limit
        c = Cache(machine)
        for n in range(200):
            c.put(n, 256)
        assert c.m.read_byte(c.sym["_x_blocks"]) == extra
        kept = [n for n in range(200) if c.get(n, 256)]
        assert kept == list(range(200 - SLOTS, 200)), (name, len(kept))
        print(f"ok  {name}: the last {SLOTS} of 200 small resources are kept")
        # large ones: the pages are the limit
        c = Cache(machine)
        for n in range(SLOTS):
            c.put(n, 8192)
        kept = sum(c.get(n, 8192) for n in range(SLOTS))
        assert kept == (SLOTS if extra else kept) and kept > 0, (name, kept)
        if not extra:
            assert kept < 16, kept
        print(f"ok  {name}: {kept} resources of 8K kept")


if __name__ == "__main__":
    main()
