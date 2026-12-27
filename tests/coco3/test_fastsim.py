#!/usr/bin/env python3
"""fastsim.c's 6809 against coco3sim.py's: every opcode, with random registers
and operands, must leave the same registers, memory and cycle count. Needs a C
compiler and the MC6809 package; no build and no game.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

The MC6809 package is wrong in two places, which are left out of the
comparison: SEX of a negative B leaves A alone (checked by itself here), and
PSHU and PULU take U where they should take S.
"""

import ctypes as ct
import os
import random
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..",
                                "tools", "coco3"))
import coco3sim  # noqa: E402
import fastsim  # noqa: E402

ROUNDS = int(os.environ.get("ROUNDS", "60"))
NOT_HERE = {0x10, 0x11, 0x3E, 0x3F, 0x103F, 0x113F, 0x13, 0x3C}  # prefixes, RESET, SWIs, SYNC, CWAI
BAD_INDEX = {0x07, 0x0A, 0x0E}                          # postbytes the 6809 hasn't
CODE = 0x4000


def main():
    random.seed(6809)
    core = fastsim.load_core()
    m = core.fs_machine().contents
    slow = coco3sim.Machine()
    sim = coco3sim.Sim(slow)
    cpu = sim.cpu
    fastsim.set_cycles(core, cpu.opcode_dict)
    ct.memset(ct.byref(m), 0, ct.sizeof(m))
    m.mmu[:], m.io[:], m.an[:] = slow.mmu, list(slow.io), [32] * 4
    m.b, m.pc, m.ram[0x38 * 0x2000 + CODE] = 0x85, CODE, 0x1D
    core.fs_step()
    sex = (m.a, m.b, m.cc & 0x0C) == (0xFF, 0x85, 0x08)
    print("SEX of a negative B:", "right" if sex else "WRONG")
    image = bytes(random.randrange(256) for _ in range(0x10000))
    base = 0x38 * 0x2000                                # (the MMU off: blocks $38-$3F)
    slow.ram[base:base + 0x10000] = image
    ct.memmove(ct.addressof(m.ram) + base, image, len(image))
    bad = checked = 0
    wrong = {}
    for op in sorted(cpu.opcode_dict):
        if op in NOT_HERE:
            continue
        for _ in range(ROUNDS):
            code = [op >> 8, op & 0xFF] if op > 0xFF else [op]
            code += [random.randrange(256) for _ in range(4)]
            post = len(code) - 4
            if coco3sim.is_indexed(op) and code[post] & 0x80 and (
                    code[post] & 0x0F in BAD_INDEX or
                    code[post] & 0x1F in (0x10, 0x12) or
                    (code[post] & 0x0F == 0x0F and code[post] != 0x9F)):
                continue
            if op in (0x1E, 0x1F):                      # like with like
                pair = random.choice(((0, 6), (8, 12)))
                code[post] = random.randrange(*pair) << 4 | random.randrange(*pair)
            if op in (0x36, 0x37):
                code[post] &= ~0x40
            for i, value in enumerate(code):
                slow.ram[base + CODE + i] = m.ram[base + CODE + i] = value
            r = {k: random.randrange(0x100, 0xF000) for k in "xyus"}
            a, b, cc, dp = (random.randrange(256) for _ in range(4))
            dp %= 0xF0
            if op == 0x1D:
                b &= 0x7F
            for reg, k in ((cpu.index_x, "x"), (cpu.index_y, "y"),
                           (cpu.user_stack_pointer, "u"), (cpu.system_stack_pointer, "s")):
                reg.set(r[k])
                setattr(m, k, r[k])
            cpu.accu_a.set(a)
            cpu.accu_b.set(b)
            cpu.direct_page.set(dp)
            cpu.set_cc(cc)
            cpu.program_counter.set(CODE)
            m.a, m.b, m.cc, m.dp, m.pc, m.bad = a, b, cc, dp, CODE, 0
            core.fs_watch(0, 0x80000)
            before, fast_before = cpu.cycles, m.cyc
            sim.step()
            core.fs_step()
            want = (cpu.program_counter.value, cpu.index_x.value, cpu.index_y.value,
                    cpu.user_stack_pointer.value, cpu.system_stack_pointer.value,
                    cpu.accu_a.value, cpu.accu_b.value, cpu.direct_page.value,
                    cpu.get_cc_value(), cpu.cycles - before)
            got = (m.pc, m.x, m.y, m.u, m.s, m.a, m.b, m.dp, m.cc, m.cyc - fast_before)
            writes = core.fs_writes().contents
            same = all(slow.ram[writes[i][1]] == m.ram[writes[i][1]]
                       for i in range(core.fs_watched()))
            checked += 1
            if want != got or not same or m.bad:
                bad += 1
                wrong[op] = wrong.get(op, 0) + 1
                if wrong[op] <= 2:
                    print(f"FAIL ${op:X} {bytes(code).hex()} cc ${cc:02X}\n  want {want}\n  got  {got}")
            for i in (*range(core.fs_watched()),):      # (start level again)
                slow.ram[writes[i][1]] = m.ram[writes[i][1]]
            for i in range(8):
                slow.ram[base + CODE + i] = m.ram[base + CODE + i] = 0
            slow.init0 = m.init0 = 0                    # ($FF90 may have been written)
    whole = bytes(slow.ram) == bytes(m.ram)
    print(f"{checked} instructions, {bad} different; memory {'the same' if whole else 'DIFFERENT'}")
    return 1 if bad or not whole or not sex else 0


if __name__ == "__main__":
    sys.exit(main())
