#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Lint the engine's C as a 16-bit program: clang's warnings with int and
pointers 16 bits wide (its MSP430 target), as CMOC has them, so that overflows,
truncations and always-true comparisons show. 6809 `asm` blocks are dropped.
A second pass takes a byte for an unsigned int: to CMOC a sum with a byte in it is unsigned,
in C it is an int, so `w > count - 64` goes another way once w is below zero.

    make -f Makefile.coco3 GAME=g BUILD=<dir> m5 > build.log
    lint16.py build.log

The files and -D options are read from the build's cmoc lines; CMOC's headers
are found through $CMOCPKGDATADIR. Run from the top of the source tree.
"""

import os
import re
import shlex
import subprocess
import sys

FLAGS = """--target=msp430 -ffreestanding -fsyntax-only -std=gnu99 -ferror-limit=0
 -Wall -Wextra -Wconstant-conversion -Wshift-overflow -Wshift-count-overflow
 -Wconditional-uninitialized -Wno-unused-parameter -Wno-unused-function
 -Wno-sign-compare -Wno-unknown-pragmas -Dinterrupt= -Dmain=cmoc_main""".split()


# CMOC declares these in headers the engine doesn't name
PRELUDE = """typedef unsigned int size_t;
void *memcpy(void *, const void *, size_t), *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t), abs(int);
size_t strlen(const char *);
char *strcpy(char *, const char *);
#line 1
"""


def without_asm(text):
    out, at = [], 0
    for m in re.finditer(r"\basm\b\s*(?:volatile\s*)?\{", text):
        if m.start() < at:
            continue
        depth, end = 1, m.end()
        while depth and end < len(text):
            depth += {"{": 1, "}": -1}.get(text[end], 0)
            end += 1
        out += [text[at:m.start()], ";" + "\n" * text[m.start():end].count("\n")]
        at = end
    return "".join(out + [text[at:]])


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    headers = os.path.join(os.environ.get("CMOCPKGDATADIR", "/usr/local/share/cmoc"), "include")
    units = {}
    for line in open(sys.argv[1], errors="replace"):
        if line.startswith("cmoc ") and " -c " in line:
            words = shlex.split(line)
            if words[-1].endswith(".c"):
                units[words[-1]] = [w for w in words if w.startswith(("-D", "-I"))]
    if not units:
        print("no cmoc compile lines in", sys.argv[1])
        return 2
    seen = []
    for path, options in sorted(units.items()):
        run = subprocess.run(["clang", *FLAGS, *options, "-I" + os.path.dirname(path), "-idirafter", headers,
                              "-x", "c", "-"], input=PRELUDE + without_asm(open(path).read()),
                             capture_output=True, text=True)
        signs = subprocess.run(["clang", *FLAGS[:4], "-Wno-everything", "-Wsign-compare", *FLAGS[-2:], *options,
                                "-Duint8_t=unsigned_byte", "-I" + os.path.dirname(path), "-idirafter", headers,
                                "-x", "c", "-"], capture_output=True, text=True,
                               input="typedef unsigned int unsigned_byte;\n" + PRELUDE + without_asm(open(path).read()))
        code = without_asm(open(path).read())
        for m in re.finditer(r"\(void\)\s*(\w+)\s*;(?:\s|/\*.*?\*/)*\(void\)\s*\w+\s*;", code, re.S):
            if m[1].isupper():
                seen.append(f"{path}:{code.count(chr(10), 0, m.start()) + 1}: warning: CMOC drops the first of two "
                            f"reads whose values aren't used ({m[1]}): asm")
        for line in run.stderr.splitlines() + [n for n in signs.stderr.splitlines() if "-Wsign-compare" in n]:
            if re.search(r": (warning|error):", line):
                line = re.sub(r"^<stdin>", path, line)
                if line not in seen:
                    seen.append(line)
    print("\n".join(seen))
    print(f"{len(units)} files, {len(seen)} finding(s)")
    return 1 if seen else 0


if __name__ == "__main__":
    sys.exit(main())
