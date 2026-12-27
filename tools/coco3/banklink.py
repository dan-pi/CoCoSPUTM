#!/usr/bin/env python3
"""SPUTM-CoCo bank linker (milestone M5).

The engine is about 60K of 6809 code; the CPU sees 64K. Code is split
into 16K banks that take turns in a code window at $2000-$5FFF (MMU slots
1-2), and everything that must always be there - the C runtime, interrupt
code, the thunks below, and all data - stays in fixed memory.

    banklink.py --out DIR --fixed a.s b.asm ... --bank 0 vm.s --bank 1 script.s ...
                [--local-ptr script.s] [--layout layout.json]

Inputs are CMOC's assembly output (.s, from `cmoc -c -i --intdir`) and
hand-written .asm files. Each file's `code` section is renamed to its bank's
section (code_b0, code_b1, ...). Other sections (rodata, rwdata, bss,
initgl) are untouched, so all data and string literals end up in fixed
memory and any bank can use any pointer to data.

Function calls are rewritten where they cross banks: a call from bank A to
a function in bank B, or from fixed code into any bank, goes to a thunk
`<name>_far` in fixed memory:

    _name_far   JSR  farcall
                FCB  first block of the bank
                FDB  _name

farcall maps the bank (two blocks into slots 1-2), records the caller's
return address and bank on a small bank stack, makes the function return
to farret, and jumps. The C stack is left exactly as the caller built it,
so arguments are where the function expects them; farret restores the
caller's bank, keeping D (the return value), U and Y. Calls within a bank,
and calls to fixed code, stay direct.

Taking a banked function's address (a function pointer) always gives its
thunk, so the pointer works whatever bank is mapped when it is called -
except in files given with --local-ptr, whose pointers to their own
functions are only ever called from the same bank (script.c's opcode
table), and stay direct for speed.

Outputs in DIR: the rewritten sources and objects, thunks.asm, engine.link
(the link script), and after `lwlink` (run by the Makefile), split.py-ready
information in banks.json.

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

CALL_OPS = {"LBSR", "BSR", "JSR", "LBRA", "BRA", "JMP"}
# a label on one of these is data (a table kept in a code section), not a
# function: references to it are never sent through thunks
DATA_OPS = {"RMB", "FCB", "FDB", "FCC", "FCN", "FQB", "ZMB", "ZMD", "EQU", "EXPORT", "IMPORT"}
FUNC_RE = re.compile(r"^\* FUNCTION (\w+)\(\): defined at")
STATIC_RE = re.compile(r"^\.static\.function\.(\w+)\s+EQU")
SECTION_RE = re.compile(r"^\s+SECTION\s+(\w+)", re.I)
EXPORT_RE = re.compile(r"^(\w+)\s+EXPORT\b")
LABEL_RE = re.compile(r"^([A-Za-z_][\w.]*)\s")
INSTR_RE = re.compile(r"^(\s+)([A-Za-z]+)(\s+)(.*)$")
SYM_RE = re.compile(r"[A-Za-z_][\w.]*")

DEFAULT_LAYOUT = {
    # MMU blocks for each 16K bank: bank n uses blocks first_block + 2n, +1
    "first_block": 0x18,
    "window": 0x2000,
    "bank_size": 0x4000,
    "fixed_code": 0x6000,      # slot 3: C runtime, thunks, fixed code
    "fixed_code_end": 0x8000,
    "low_code": 0x0600,        # slot 0 above the stack: more fixed code and
                               # data (bss_lo, zeroed by zero_low_bss)
    "low_code_end": 0x2000,
    "data": 0xE000,            # slot 7: all data up to the constant page
    "data_end": 0xFE00,
}


class Unit:
    def __init__(self, path, bank, local_ptr=False, low=False, low_bss=False, bank_bss=False, low_code=False, bank_rodata=False):
        self.path = path
        self.bank = bank            # None for fixed
        self.low_code = low_code
        self.bank_rodata = bank_rodata
        self.local_ptr = local_ptr
        self.low = low              # fixed code and constants go to slot 0
        self.low_bss = low_bss      # uninitialised data goes to slot 0
        self.bank_bss = bank_bss    # ... or into its own bank (RAM, zeroed in
                                    # the image), read only while it's mapped
        self.text = open(path).read().split("\n")
        self.tag = re.sub(r"\W", "_", os.path.splitext(os.path.basename(path))[0])
        self.functions = set()      # labels of functions defined here
        self.statics = set()
        self.exports = set()
        self.bare = set()           # ... hand-written, the label alone on its line
        self.is_c = path.endswith(".s")
        self.scan()

    def scan(self):
        section = None
        for line in self.text:
            m = SECTION_RE.match(line)
            if m:
                section = m.group(1).lower()
                continue
            m = FUNC_RE.match(line)
            if m:
                self.functions.add("_" + m.group(1))
                continue
            m = STATIC_RE.match(line)
            if m:
                self.statics.add("_" + m.group(1))
                continue
            m = EXPORT_RE.match(line)
            if m:
                self.exports.add(m.group(1))
        if not self.is_c:
            # hand-written: exported labels in its code section count as functions
            section = None
            for at, line in enumerate(self.text):
                m = SECTION_RE.match(line)
                if m:
                    section = m.group(1).lower()
                    continue
                m = LABEL_RE.match(line)
                words = line.split()
                is_data = len(words) > 1 and words[1].upper() in DATA_OPS
                if m and section in ("code", "code_lo") and m.group(1) in self.exports and not is_data:
                    self.functions.add(m.group(1))
                elif section in ("code", "code_lo") and line.strip() in self.exports:
                    if line == line.lstrip() and self.first_op(at + 1) not in DATA_OPS:
                        self.bare.add(line.strip())

    def first_op(self, at):
        """The first instruction or directive at or after line `at`."""
        for line in self.text[at:]:
            m = INSTR_RE.match(line + " ")
            if m:
                return m.group(2).upper()
        return ""

    def static_alias(self, name):
        return f"__s_{self.tag}{name}"



BANK5_AT = 0x2000           # --bank5-at: past what else its block holds
BANK5_BLOCK = 0x3D          # --bank5-block: v3 puts bank 5 in $28-$29 (heap blocks given up)


def bank_block(bank):
    """The first of a bank's two blocks: banks 0-4 from $18 on; bank 5 (the
    xSID's C64 sound driver, sid_glue.asm + the generated sid_drv.asm) in $3D-$3E, two of the blocks
    Disk BASIC leaves, which the resource cache gives up in XSID builds.
    V3 bank 6 uses $3C-$3D, also reserved from the cache."""
    return BANK5_BLOCK if bank == 5 else 0x3C if bank == 6 else 0x18 + 2 * bank

def build(units, out, layout):
    os.makedirs(out, exist_ok=True)
    # where every exported function lives
    home = {}
    for u in units:
        for f in u.functions - u.statics:
            if f in home and home[f] is not u:
                raise SystemExit(f"{f} defined in both {home[f].path} and {u.path}")
            home[f] = u
    # Bare labels count where only one file has the name. (Two can, each
    # under its own lwasm conditional, which this script doesn't read.)
    for u in units:
        for f in u.bare:
            if f not in home and sum(f in v.bare for v in units) == 1:
                u.functions.add(f)
                home[f] = u
    thunks = {}                     # thunk name -> (bank, target symbol)

    def far(sym, bank):
        thunks[sym + "_far"] = (bank, sym)
        return sym + "_far"

    for u in units:
        lines = []
        section = None
        for line in u.text:
            m = SECTION_RE.match(line)
            if m:
                section = m.group(1).lower()
                if u.bank is not None and section == "code":
                    line = line.replace(m.group(1), f"code_b{u.bank}", 1)
                elif u.low and section in ("code", "rodata"):
                    line = line.replace(m.group(1), "code_lo", 1)
                elif u.low_code and section == "code":
                    line = line.replace(m.group(1), "code_lo", 1)
                elif u.bank_rodata and u.bank is not None and section == "rodata":
                    line = line.replace(m.group(1), f"code_b{u.bank}", 1)
                if u.low_bss and section == "bss":
                    line = line.replace(m.group(1), "bss_lo", 1)
                elif u.bank_bss and u.bank is not None and section == "bss":
                    line = line.replace(m.group(1), f"code_b{u.bank}", 1)
                lines.append(line)
                continue
            m = INSTR_RE.match(line)
            if not m or line.lstrip().startswith("*"):
                lines.append(line)
                continue
            indent, op, sp, rest = m.groups()
            operand, _, comment = rest.partition("\t")
            op_u = op.upper()
            is_call = op_u in CALL_OPS
            new_operand = operand

            def repl(mm):
                s = mm.group(0)
                target = home.get(s)
                static = s in u.statics and s in u.functions
                if is_call:
                    if target is None or target is u:
                        return s
                    if target.bank is None:
                        return s
                    if target.bank == u.bank:
                        return s
                    return far(s, target.bank)
                # an address taken: data references stay; function pointers
                # to banked code go through thunks
                if static and u.bank is not None:
                    if u.local_ptr:
                        return s
                    return far(u.static_alias(s), u.bank)
                if target is not None and target.bank is not None:
                    if u.local_ptr and target is u:
                        return s
                    return far(s, target.bank)
                return s

            if op_u not in ("EXPORT", "IMPORT", "EQU", "SECTION", "ENDSECTION", "RMB", "FCC"):
                new_operand = SYM_RE.sub(repl, operand)
            lines.append(f"{indent}{op}{sp}{new_operand}" + (f"\t{comment}" if comment else ""))
        # aliases for statics whose thunks are needed
        extra = []
        for f in sorted(u.statics):
            alias = u.static_alias(f)
            if alias + "_far" in thunks:
                extra += [f"{alias}\tEXPORT", f"{alias}\tEQU\t{f}"]
        if extra:
            # an EQU needs to sit in a section; put it in the unit's first code section
            for i, line in enumerate(lines):
                m = SECTION_RE.match(line)
                if m and m.group(1).lower().startswith("code"):
                    lines[i + 1:i + 1] = extra
                    break
        # imports for thunks this file refers to
        used = sorted({t for t in thunks if re.search(r"\b" + re.escape(t) + r"\b", "\n".join(lines))})
        defined_here = set()
        imports = [f"{t}\tIMPORT" for t in used if t not in defined_here]
        for i, line in enumerate(lines):
            m = SECTION_RE.match(line)
            if m:
                lines[i:i] = imports
                break
        name = os.path.basename(u.path)
        with open(os.path.join(out, name), "w") as f:
            f.write("\n".join(lines))

    # thunks: fixed code
    tl = ["; made by tools/coco3/banklink.py; do not edit",
          "        SECTION code",
          "        IMPORT  farcall"]
    for t, (bank, target) in sorted(thunks.items()):
        tl.append(f"{t}\tEXPORT")
    for t, (bank, target) in sorted(thunks.items()):
        tl.append(f"        IMPORT  {target}")
    for t, (bank, target) in sorted(thunks.items()):
        block = bank_block(bank)
        tl += [f"{t}\tJSR\tfarcall", f"\tFCB\t${block:02X}", f"\tFDB\t{target}"]
    tl.append("        ENDSECTION")
    with open(os.path.join(out, "thunks.asm"), "w") as f:
        f.write("\n".join(tl) + "\n")

    # link script
    banks = sorted({u.bank for u in units if u.bank is not None})
    ls = ["define basesympat s_%s", "define lensympat l_%s",
          f"section start load {layout['fixed_code']:04X}",
          "section code",
          f"section code_lo load {layout['low_code']:04X}",
          "section bss_lo,bss",
          f"section constructors_start load {layout['data']:04X}",
          "section constructors", "section constructors_end",
          "section destructors_start", "section destructors", "section destructors_end",
          "section initgl_start", "section initgl", "section initgl_end",
          "section rodata", "section rwdata", "section bss,bss", "section program_end"]
    for b in banks:
        ls.append(f"section code_b{b} load {BANK5_AT if b == 5 else layout['window']:04X}")
    ls.append("entry program_start")
    with open(os.path.join(out, "engine.link"), "w") as f:
        f.write("\n".join(ls) + "\n")
    with open(os.path.join(out, "banks.json"), "w") as f:
        json.dump({"layout": layout, "banks": banks,
                   "units": {os.path.basename(u.path): u.bank for u in units},
                   "thunks": len(thunks)}, f, indent=1)
    return thunks


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", required=True)
    ap.add_argument("--fixed", nargs="*", default=[])
    ap.add_argument("--bank", nargs="+", action="append", default=[], metavar=("N", "FILE"))
    ap.add_argument("--local-ptr", nargs="*", default=[])
    ap.add_argument("--low", nargs="*", default=[], help="fixed files whose code goes to slot 0")
    ap.add_argument("--low-bss", nargs="*", default=[], help="files whose bss goes to slot 0")
    ap.add_argument("--bank-bss", nargs="*", default=[], help="banked files whose bss stays in their bank")
    ap.add_argument("--low-code", nargs="*", default=[], help="fixed files whose code, but not constants, goes to slot 0")
    ap.add_argument("--bank-rodata", nargs="*", default=[], help="bank-private constants; never return/pass their pointers across banks")
    ap.add_argument("--bank5-block", default="0x3D", help="first MMU block of bank 5")
    ap.add_argument("--bank5-at", default="0x2000", help="where bank 5 starts in the window")
    a = ap.parse_args()
    global BANK5_BLOCK, BANK5_AT
    BANK5_AT = int(a.bank5_at, 0)
    BANK5_BLOCK = int(a.bank5_block, 0)
    local = {os.path.basename(p) for p in a.local_ptr}
    low = {os.path.basename(p) for p in a.low}
    low_bss = {os.path.basename(p) for p in a.low_bss}
    bank_bss = {os.path.basename(p) for p in a.bank_bss}
    low_code = {os.path.basename(p) for p in a.low_code}
    bank_rodata = {os.path.basename(p) for p in a.bank_rodata}
    units = [Unit(p, None, low=os.path.basename(p) in low, low_bss=os.path.basename(p) in low_bss, low_code=os.path.basename(p) in low_code)
             for p in a.fixed]
    for spec in a.bank:
        n = int(spec[0])
        units += [Unit(p, n, os.path.basename(p) in local, low_bss=os.path.basename(p) in low_bss,
                       bank_bss=os.path.basename(p) in bank_bss, bank_rodata=os.path.basename(p) in bank_rodata)
                  for p in spec[1:]]
    thunks = build(units, a.out, DEFAULT_LAYOUT)
    with open(os.path.join(a.out, "blocks.json"), "w") as f:
        f.write('{"bank5": %d}\n' % BANK5_BLOCK)
    print(f"{len(units)} files, {len(thunks)} thunks")
    return 0


if __name__ == "__main__":
    sys.exit(main())
