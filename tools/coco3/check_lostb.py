#!/usr/bin/env python3
"""Fail the build if CMOC dropped the load of an array index.

CMOC 0.1.101 and 0.1.102 at -O2 take `LDB index` out when a later
instruction writes B, although that instruction is `LDB D,X`, which reads B
as the index first, so `array[byte_index]` reads whatever B held. The fix is
a patch to CMOC (cmoc/README.md); this catches a build made without it.
Two more, patched too, leave `CMPB D,X` or `SUBB D,X`, with B both the operand
and the index. Another, removeUselessOps, does the same to `stack[sp++] = f();`
and is not patched: write it as two statements.

    check_lostb.py FILE.s ...

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import re
import sys

# the peephole rules that have dropped a load that was still needed: the
# second, removeUselessOps, on `array[sp++] = function()`
NOTE = re.compile(r"removeUselessLdaOrLdb|removeUselessOps:\s+LD[BD]\b")
BOTH = re.compile(r"\S*\t(?:ADD|SUB|AND|OR|EOR|CMP|ADC|SBC)B[ \t]+\[?[BD],[XYUS]")
LINE = re.compile(r"\* Line (\S+:\d+)")
INS = re.compile(r"^\S*\t([A-Z][A-Z0-9]*)(?:[ \t]+(\S+))?")
LABEL = re.compile(r"^(?:\S+\tEQU\b|[^\s*]\S*[ \t]*$)")


def first_use(op, arg):
    """What an instruction does with B first: 'read', 'write' or None."""
    if re.match(r"\[?[BD],[XYUS]", arg) or op in ("STB", "STD", "ABX"):
        return "read"
    if op in ("ADDB", "ADDD", "SUBB", "SUBD", "ANDB", "ORB", "EORB", "CMPB", "CMPD",
              "LSLB", "ASLB", "LSRB", "ASRB", "ROLB", "RORB", "INCB", "DECB", "TSTB",
              "COMB", "NEGB", "MUL", "SEX", "ADCB", "SBCB", "BITB"):
        return "read"
    if op in ("PSHS", "TFR", "EXG") and arg.split(",")[0] in ("B", "D"):
        return "read"
    if op in ("LDB", "LDD", "CLRB") or re.match(r"(L?B[A-Z]{2}|JSR|JMP|RTS)$", op):
        return "write"  # (or control leaves: nothing more to see here)
    return None


def lost_loads(lines):
    """[source line] of every index used with its load missing."""
    out, src = [], "?"
    for i, line in enumerate(lines):
        m = LINE.match(line)
        if m:
            src = m.group(1)
        if BOTH.match(line):             # B is the operand and the index: never meant
            out.append(src)
        if not NOTE.search(line):
            continue
        for later in lines[i + 1:]:
            if LABEL.match(later):
                break
            m = INS.match(later)
            if not m or later.startswith("*"):
                continue
            use = first_use(m.group(1), m.group(2) or "")
            if use == "read":
                out.append(src)
            if use:
                break
    return out


def main():
    bad = [(p, src) for p in sys.argv[1:] for src in lost_loads(open(p).read().split("\n"))]
    for path, src in bad[:10]:
        print("check_lostb: %s: %s: an array index is used but never loaded" % (path, src))
    if bad:
        sys.exit("check_lostb: %d place(s). Build CMOC with tools/coco3/cmoc/"
                 "dropped-index-load.patch" % len(bad))


if __name__ == "__main__":
    main()
