#!/usr/bin/env python3
"""Call-graph checks of a linked engine build, from its listings and map.

stack      the deepest the C stack can get (main program, plus an IRQ with a
           FIRQ on top of it), against the space below $0600; and the deepest
           nesting of far calls, against farcall's bank stack
interrupts what the interrupt handlers can reach: the IRQ may only call into
           the sound bank (platform_irq keeps slots 1-2 for that), the FIRQ and
           NMI handlers into no bank at all

    check_calls.py BUILD/m5/eng-GAME [--chain]

An estimate, erring high: calls through pointers may reach any function whose
address is taken, recursion is followed once round (and reported), and the C
library's own use is a fixed allowance. Exit status 1 if a limit is broken.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import argparse
import collections
import re
import sys

import listings

STACK_BYTES = 0x0600
BANK_STACK = 48                 # farcall's MAX_DEPTH
SOUND_BANK = 4
LIBRARY = 24                    # allowance for a C library routine
FARCALL = 5                     # farcall / farret's own pushes
IRQ_REGS, FIRQ_REGS = 12, 3
# interrupt handlers, and the banks each may call into
ROOTS = {"_platform_irq": {SOUND_BANK}, "_sound_firq": set(), "fdc_nmi": set()}
CALLS = {"JSR", "LBSR", "BSR"}
JUMPS = {"JMP", "LBRA", "BRA"}
SIZES = {"CC": 1, "A": 1, "B": 1, "DP": 1, "D": 2, "X": 2, "Y": 2, "U": 2, "S": 2, "PC": 2}


class Function:
    def __init__(self, name, unit, bank):
        self.name, self.unit, self.bank = name, unit, bank
        self.calls = []             # (stack depth here, key or None, what)
        self.local = 0


def graph(build):
    by_address, entries, taken = {}, {}, set()
    called = set()
    for line in build.lines:
        if line.op in CALLS | JUMPS:
            m = re.match(r"[<>]?([A-Za-z_][\w.]*)", line.operand)
            if m:
                called.add((line.unit, m.group(1)))
    exports_called = {name for _u, name in called}
    functions, current = {}, {}
    for line in build.lines:
        unit = line.unit
        if unit == "thunks.asm":
            continue
        start = None
        if unit.endswith(".s"):
            # CMOC: the label that follows the "* FUNCTION name()" comment
            if line.function and line.label == line.function and line.op == "EQU":
                start = line.label
        elif line.label and (line.label in ROOTS or (unit, line.label) in called or
                             (line.label.startswith("_") and line.label in exports_called)):
            start = line.label
        if start:
            current[unit] = functions[unit, start] = Function(start, unit, line.bank)
            current[unit].depth = current[unit].frame = 0
        f = current.get(unit)
        if not f or not line.size or not line.op:
            continue
        op, operand = line.op, line.operand
        if op in ("PSHS", "PULS"):
            regs = operand.upper().split(",")
            size = sum(SIZES.get(r, 0) for r in regs)
            if op == "PSHS":
                f.depth += size
            elif "PC" not in regs:  # (a return leaves the depth of what follows)
                f.depth = max(0, f.depth - size)
        elif op == "LEAU" and operand == ",S":
            f.frame = f.depth
        elif op == "LEAS":
            m = re.match(r"(-?\d+),S$", operand)
            if m:
                f.depth = max(0, f.depth - int(m.group(1)))
            elif operand == ",U":
                f.depth = f.frame
        elif op in CALLS or op in JUMPS:
            m = re.match(r"[<>]?([A-Za-z_][\w.]*)(?:,PCR)?$", operand)
            name = m and m.group(1)
            if not name:
                if op in CALLS or "[" in operand:
                    f.calls.append((f.depth + 2, None, "a pointer"))
            else:
                target = name[:-4] if name.endswith("_far") else name
                if op in CALLS or name.endswith("_far") or (unit, target) in functions or target.startswith("_"):
                    extra = 2 if op in CALLS else 0
                    f.calls.append((f.depth + extra, (unit, target), "far" if name.endswith("_far") else "near"))
        f.local = max(f.local, f.depth)
    # calls to another unit, and addresses taken
    owners = {}
    for unit, name in functions:
        if name in build.exported:
            owners[name] = (unit, name)

    def key(unit, name):
        if (unit, name) in functions:
            return unit, name
        if name in owners:
            return owners[name]
        m = re.match(r"__s_(\w+?)(_[a-z]\w*)$", name)     # banklink's alias for a static
        if m:
            found = [k for k in functions if k[1] == m.group(2) and name.startswith("__s_" + re.sub(r"\W", "_", k[0][:-2]))]
            if found:
                return found[0]
        return None

    for line in build.lines:
        if line.op and line.op not in CALLS | JUMPS | {"EXPORT", "IMPORT"}:
            for name in re.findall(r"[A-Za-z_][\w.]*", line.operand):
                k = key(line.unit, name[:-4] if name.endswith("_far") else name)
                if k:
                    taken.add(k)
    for f in functions.values():
        f.calls = [(d, None if k is None else (key(*k) or ("library", k[1])), how) for d, k, how in f.calls]
    return functions, taken


class Walk:
    def __init__(self, functions, taken):
        self.functions, self.taken = functions, taken
        self.memo, self.cycles = {}, set()

    def targets(self, f, k):
        if k is not None:
            return [k]
        # a pointer: the tables of the same file if it has any, else anything taken
        same = [t for t in self.taken if t[0] == f.unit]
        return sorted(same or self.taken)

    def depth(self, k, path=()):
        """(bytes, far calls nested, chain) of the worst way down from k."""
        if k[0] == "library":
            return LIBRARY, 0, (k[1],)
        if k in path:
            self.cycles.add(tuple(n for _u, n in path[path.index(k):]))
            return 0, 0, ()
        if k in self.memo:
            return self.memo[k]
        f = self.functions[k]
        best, far, chain = f.local, 0, ()
        for d, target, how in f.calls:
            for t in self.targets(f, target):
                if t == k:
                    continue
                other = self.functions.get(t)
                crossing = how == "far" or bool(target is None and other and other.bank not in (None, f.bank))
                below, nested, names = self.depth(t, path + (k,))
                total = d + below + (FARCALL if crossing else 0)
                if total > best:
                    best, chain = total, names
                far = max(far, nested + crossing)
        result = best, far, (f.name,) + chain
        if not path or len(path) < 2:
            self.memo[k] = result
        self.memo.setdefault(k, result)
        return result

    def reach(self, root):
        seen, todo = set(), [root]
        while todo:
            k = todo.pop()
            if k in seen or k not in self.functions:
                continue
            seen.add(k)
            f = self.functions[k]
            for _d, target, _how in f.calls:
                if target is None and f.name == "_platform_irq":
                    todo += [t for t in self.functions if t[1] == "_frame_hook"]
                else:
                    todo += self.targets(f, target)
        return [self.functions[k] for k in seen]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("build")
    ap.add_argument("--chain", action="store_true", help="print the deepest call chain")
    a = ap.parse_args()
    functions, taken = graph(listings.Build(a.build))
    walk = Walk(functions, taken)
    sys.setrecursionlimit(10000)
    named = {name: k for k in functions for name in [k[1]]}
    bad = []

    def worst(name):
        return walk.depth(named[name]) if name in named else (0, 0, ())

    main_bytes, far, chain = worst("_main")
    irq = IRQ_REGS + max(worst("_platform_irq")[0], 2 + worst("_frame_hook")[0])
    firq = FIRQ_REGS + worst("_sound_firq")[0]
    total = main_bytes + irq + firq
    print(f"stack: {main_bytes} main + {irq} IRQ + {firq} FIRQ = {total} of {STACK_BYTES} bytes; "
          f"far calls nested {far} of {BANK_STACK}; {len(walk.cycles)} recursive cycle(s)")
    if a.chain:
        print("  " + " > ".join(chain))
    if not main_bytes:
        bad.append("no _main in the graph")
    if total > STACK_BYTES:
        bad.append(f"the stack can reach {total} bytes, {total - STACK_BYTES} too many")
    for root, allowed in ROOTS.items():
        if root not in named:
            continue
        for f in walk.reach(named[root]):
            if f.bank is not None and f.bank not in allowed:
                bad.append(f"{root} can reach {f.name} ({f.unit}, bank {f.bank})")
    if not ROOTS.keys() <= named.keys():
        bad.append("an interrupt handler is missing from the graph")
    for what in sorted(set(bad)):
        print("interrupts/stack: " + what)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
