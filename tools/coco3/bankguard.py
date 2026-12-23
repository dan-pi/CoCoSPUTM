#!/usr/bin/env python3
"""Run-time check of bank switching in the headless harness, for what
check_banks.py can't see: calls through pointers, pointers into one bank used
while another is mapped. While the engine runs:

  - code executing in the window ($2000-$5FFF) must be in the bank the far
    call code says is mapped (_bank_current), at the start of an instruction;
  - nothing may write over a bank's instructions or constants (self-modified
    operands named by a store apart).

It also notes the deepest the stack has been. Reads of the wrong bank's data
are not seen. Use: simengine.py --guard BUILD/m5/eng-GAME ...

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import os
import re

import listings

DATA = {"FCB", "FDB", "FCC", "FCN", "FQB", "ZMB", "ZMD", "RMB"}
STORES = re.compile(r"^(ST[ABDXYUS]|CLR|INC|DEC|NEG|COM|ASL|LSL|LSR|ASR|ROL|ROR)$")


class BankError(AssertionError):
    pass


class Guard:
    def __init__(self, path, engine):
        build = listings.Build(path)
        self.engine, self.machine, self.cpu = engine, engine.m, engine.sim.cpu
        self.current = engine.sym["_bank_current"]
        self.starts, self.fixed_bytes, allowed = {}, {}, {}
        self.blocks = {}                        # first block -> bank number
        for bank in sorted(set(b for b in build.banks.values() if b is not None)):
            block = 0x3D if bank == 5 else 0x3C if bank == 6 else 0x18 + 2 * bank
            self.blocks[block] = bank
            self.starts[bank], self.fixed_bytes[bank], allowed[bank] = set(), set(), set()
        for line in build.lines:
            if line.bank is None or line.address is None or not line.size:
                continue
            self.fixed_bytes[line.bank].update(range(line.address, line.address + line.size))
            if line.op not in DATA:
                self.starts[line.bank].add(line.address)
            if line.op and STORES.match(line.op):
                m = re.match(r"[<>]?([A-Za-z_][\w.]*)(?:\+(\d+))?$", line.operand)
                found = m and build.resolve(m.group(1), line.unit)
                if found:
                    at = found[0] + int(m.group(2) or 0)
                    allowed[line.bank].update((at, at + 1))
        for bank in self.fixed_bytes:
            self.fixed_bytes[bank] -= allowed[bank]
        self.low_sp = 0x10000
        self.stack_top = None
        step, write = engine.sim.step, engine.m.write_byte

        def checked_step():
            pc = self.cpu.program_counter.value
            if 0x2000 <= pc < 0x6000:
                self.fetch(pc)
            step()
            sp = self.cpu.system_stack_pointer.value
            if sp < 0x0600:
                self.low_sp = min(self.low_sp, sp)

        def checked_write(address, value):
            address &= 0xFFFF
            if 0x2000 <= address < 0x6000:
                bank = self.mapped()
                if bank is not None and address in self.fixed_bytes[bank]:
                    self.fail(f"write of ${value & 0xFF:02X} to ${address:04X}, bank {bank}'s code or constants")
            write(address, value)

        engine.sim.step, engine.m.write_byte = checked_step, checked_write

    def mapped(self):
        one, two = self.machine.mmu[1], self.machine.mmu[2]
        return self.blocks.get(one) if two == one + 1 else None

    def fetch(self, pc):
        bank = self.mapped()
        if bank is None:
            self.fail(f"code at ${pc:04X} with no bank mapped")
        current = self.blocks.get(self.machine.read_byte(self.current))
        if bank != current:
            self.fail(f"code at ${pc:04X} in bank {bank}, but the far calls have bank {current} mapped")
        if pc not in self.starts[bank]:
            self.fail(f"${pc:04X} is not an instruction of bank {bank}")

    def fail(self, what):
        pc = self.cpu.program_counter.value
        raise BankError(f"bank guard: {what} (pc ${pc:04X}, slots 1-2 ${self.machine.mmu[1]:02X} ${self.machine.mmu[2]:02X})")
