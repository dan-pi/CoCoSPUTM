#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""vm_asm.asm and script_asm.asm, run by sim6809 against what the C they
replaced did, on random data. No game files needed.

    python3 tests/coco3/test_vm_asm.py
"""
import os
import random
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sim6809  # noqa: E402

PLAT = os.path.join(HERE, "..", "..", "src", "platform", "coco3")

# what the two files import: data, and stubs for the C they call
STUBS = """
        SECTION code
        EXPORT  _pc,_opcode,_param_mask,_break_script,_opcode_jump_table
        EXPORT  _obj_page,_obj_offset,_obj_id,_res_mapped,_map_ds_heap_page
        EXPORT  _param_var8,_param_var16,op_hook,map_hook
_param_var8     LDB     #$A5
        RTS
_param_var16    LDD     #$BEEF
        RTS
_map_ds_heap_page
map_hook        RTS
op_hook         LDY     #0              ; (a handler may change Y)
        RTS
_pc             RMB     2
_opcode         RMB     1
_param_mask     RMB     1
_break_script   RMB     1
_opcode_jump_table RMB  256
_obj_page       RMB     256
_obj_offset     RMB     256
_obj_id         RMB     512
_res_mapped     RMB     2
        ENDSECTION
"""

fails = 0


def check(name, ok):
    global fails
    if not ok:
        fails += 1
        if fails < 10:
            print("FAIL", name)


def build(tmp, v3):
    stubs = os.path.join(tmp, "stubs.asm")
    open(stubs, "w").write(STUBS)
    objs = []
    for src in (os.path.join(PLAT, "vm_asm.asm"), os.path.join(PLAT, "script_asm.asm"), stubs):
        obj = os.path.join(tmp, os.path.basename(src) + ".o")
        subprocess.run(["lwasm", *(["--define=SCUMM_V3=1"] if v3 else []), "--format=obj", "-o", obj, src], check=True)
        objs.append(obj)
    link = os.path.join(tmp, "l")
    open(link, "w").write("section code load 4000\n")
    out, mp = os.path.join(tmp, "a.bin"), os.path.join(tmp, "a.map")
    subprocess.run(["lwlink", "--format=raw", "--script=" + link, "--map=" + mp, "-o", out] + objs,
                   check=True)
    sym = {m.group(1): int(m.group(2), 16) for m in
           (re.match(r"Symbol: (\w+) \(.*\) = ([0-9A-F]+)", ln) for ln in open(mp)) if m}
    return open(out, "rb").read(), sym


def run(v3):
    # where an object header has its height: v3's walk-to point is two words
    high = 15 if v3 else 13
    rng = random.Random(1)
    with tempfile.TemporaryDirectory() as tmp:
        code, sym = build(tmp, v3)
    c = sim6809.CPU()
    c.m[0x4000:0x4000 + len(code)] = code

    def call(name, *args):
        c.s = 0x7F00
        for v in reversed(args):
            c.s -= 2
            c.wr16(c.s, v)
        c.y, c.u = 0x1234, 0x5678
        c.call(sym[name])
        check(name + " keeps Y and U", (c.y, c.u) == (0x1234, 0x5678))
        return c.b

    def put(a, data):
        c.m[a:a + len(data)] = bytes(data)

    for _ in range(300):                     # timers
        state = [rng.choice([0, 1, 2, 2, 0x82]) for _ in range(20)]
        timer = [rng.choice([-1, -2, -5, -256, -65536, -70000, -rng.randrange(1, 400)])
                 for _ in range(20)]
        el = rng.choice([1, 2, 5, 60, 255])
        put(0x3000, state)
        put(0x3100, b"".join(t.to_bytes(4, "big", signed=True) for t in timer))
        woken, s = [], 0
        while True:
            s = call("_vm_timer_next", s, el, 0x3000, 0x3100)
            if s == 0xFF:
                break
            woken.append(s)
            s += 1
        want = [t + el if st == 2 else t for t, st in zip(timer, state)]
        got = [int.from_bytes(c.m[0x3100 + 4 * i:0x3104 + 4 * i], "big", signed=True) for i in range(20)]
        check("timers", got == want)
        check("woken", woken == [i for i in range(20) if state[i] == 2 and want[i] >= 0])

    for _ in range(500):                     # a global script's slot
        state = [rng.choice([0, 1, 2, 0x80, 0x81]) for _ in range(20)]
        kind = [rng.choice([0, 1, 8, 9]) for _ in range(20)]
        ids = [rng.randrange(6) for _ in range(20)]
        put(0x3000, state), put(0x3100, kind), put(0x3200, ids)
        want = next((i for i in range(20) if state[i] & 7 and kind[i] & 1 and ids[i] == 3), 0xFF)
        check("find", call("_vm_find_global_slot", 3, 0x3000, 0x3100, 0x3200) == want)

    for _ in range(300):                     # objects in one place
        n = rng.randrange(1, 16)
        hdr = []
        for i in range(n):
            h = [0] * 17
            x, y = rng.randrange(2), rng.randrange(2)
            w, ht = rng.randrange(1, 3), rng.randrange(1, 3)
            h[7], h[8], h[9] = x, y | rng.choice([0, 0x80]), w
            h[high] = ht << 3 | rng.randrange(8)
            hdr.append(h)
            put(0x2000 + 17 * i, h)
            c.m[sym["_obj_page"] + i] = rng.randrange(3)
            c.m[sym["_obj_offset"] + i] = 17 * i
            put(sym["_obj_id"] + 2 * i, (100 + i).to_bytes(2, "big"))
        put(sym["_res_mapped"], (0x2000).to_bytes(2, "big"))
        k = rng.randrange(n)
        place = lambda h: (h[7], h[8] & 0x7F, h[9], h[high] >> 3)
        put(0x3000, place(hdr[k]))
        got, i = [], 0
        while True:
            i = call("_vm_same_place", i, n, 0x3000, 100 + k)
            if i == 0xFF:
                break
            got.append(i)
            i += 1
        check("same place", got == [i for i in range(n) if i != k and place(hdr[i]) == place(hdr[k])])

    for _ in range(400):                     # parameters
        op, mask = rng.randrange(256), rng.choice([0x80, 0x40, 0x20])
        lo, hi = rng.randrange(256), rng.randrange(256)
        put(0x3000, [lo, hi])
        for name, plain, var, size in (("_resolve_next_param8", lo, 0xA5, 1),
                                       ("_resolve_next_param16", lo | hi << 8, 0xBEEF, 2)):
            c.m[sym["_opcode"]], c.m[sym["_param_mask"]] = op, mask
            put(sym["_pc"], (0x3000).to_bytes(2, "big"))
            call(name)
            got = c.b if size == 1 else c.a << 8 | c.b
            check(name, got == (var if op & mask else plain)
                  and c.m[sym["_param_mask"]] == mask >> 1
                  and (op & mask or c.rd16(sym["_pc"]) == 0x3000 + size))

    # the opcode loop: each opcode goes to its handler until the slot stops
    if "_script_run_ops" not in sym:        # (v3's loop is C)
        return
    seen = []
    handlers = sym["op_hook"]

    def handler(cpu):
        cpu.y = 0                            # (a handler may change Y)
        seen.append(cpu.m[sym["_opcode"]])
        if len(seen) == stop_at:
            how = rng.choice(["invalid", "state", "break"])
            cpu.m[{"invalid": 0x3000, "state": 0x3001, "break": sym["_break_script"]}[how]] = \
                {"invalid": 0, "state": 2, "break": 1}[how]

    c.hooks[handlers] = handler
    for i in range(128):
        put(sym["_opcode_jump_table"] + 2 * i, handlers.to_bytes(2, "big"))
    for _ in range(50):
        prog = [rng.randrange(256) for _ in range(30)]
        stop_at = rng.randrange(1, 30)
        put(0x3100, prog)
        put(sym["_pc"], (0x3100).to_bytes(2, "big"))
        put(0x3000, [1, rng.choice([1, 0x81])])
        c.m[sym["_break_script"]] = 0
        seen.clear()
        call("_script_run_ops", 0x3000, 0x3001)
        check("loop", seen == prog[:stop_at] and c.rd16(sym["_pc"]) == 0x3100 + stop_at)


def main():
    for v3 in (False, True):
        run(v3)
    print("%d failure(s)" % fails)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
