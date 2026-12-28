#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Size trial: the engine's C files compiled by VBCC's 6809 backend (vbcchc12 -cpu=6809)
against CMOC's code sizes, from a finished CMOC build (BUILD/m5/eng-GAME/s/*.o).

  VBCC_CC=vbcchc12 VASM=vasm6809_std LWOBJDUMP=lwobjdump \
  python3 tools/coco3/vbcc_size_trial.py /tmp/nc_zak/m5/eng-zak/s walk_box actor inventory ui_strings

VBCC's preprocessor ignores #pragma once, so the files go through gcc -E first. Only the
code section is compared; calls to VBCC's runtime helpers (__divint32, __lsll ...) stay
unresolved, and nothing is linked.
"""
import os, re, subprocess, sys

VBCC = os.environ.get("VBCC_CC", "vbcchc12")
VASM = os.environ.get("VASM", "vasm6809_std")
OBJDUMP = os.environ.get("LWOBJDUMP", "lwobjdump")
CMOC_INC = os.environ.get("CMOC_INC", "/opt/cmoc101/share/cmoc/include")
DEFS = ["-DGAME_ZAK", "-DSPUTM_BANKLINK", "-DXSID=0", "-DGMC=0", "-DSUPERSPRITE_VM=1",
        "-DSSC_MUSIC=0", "-DDISK_TRACKS=80", "-Isrc/platform/coco3/include", "-Isrc/platform/coco3",
        "-Isrc", f"-I{CMOC_INC}", "-D__far=", "-D__huge=", "-D__task=", "-D__zpage=", "-Dinline=",
        "-D__CMOC__=1"]


def main():
    cmoc_dir, files = sys.argv[1], sys.argv[2:]
    out = "/tmp/vbcc_trial"
    os.makedirs(out, exist_ok=True)
    tc = tv = 0
    for f in files:
        i, s, o = (f"{out}/{f}.{e}" for e in ("i", "s", "o"))
        src = f"src/{f}.c" if os.path.exists(f"src/{f}.c") else f"src/platform/coco3/{f}.c"
        subprocess.run(["gcc", "-E", "-P", "-x", "c"] + DEFS + [src, "-o", i], check=True)
        r = subprocess.run([VBCC, "-cpu=6809", "-O=" + os.environ.get("VBCC_OPT", "3"), "-size", i, f"-o={s}"], capture_output=True, text=True)
        errs = [l for l in (r.stdout + r.stderr).splitlines() if "error" in l.lower()]
        if errs or not os.path.getsize(s):
            print(f"{f}: VBCC failed ({len(errs)} errors) {errs[:1]}")
            continue
        r = subprocess.run([VASM, "-opt-branch", "-Fvobj", "-o", o, s], capture_output=True, text=True)
        m = re.search(r"\.text\(\w+\):\s+(\d+) bytes", r.stdout + r.stderr)
        v = int(m.group(1))
        d = subprocess.run([OBJDUMP, f"{cmoc_dir}/{f}.o"], capture_output=True, text=True).stdout
        c = max(int(x, 16) for x in re.findall(r"CODE ([0-9A-F]+) bytes", d))
        print(f"{f}: cmoc {c}  vbcc {v}  ({100 * v // c - 100:+d}%)")
        tc, tv = tc + c, tv + v
    if tc:
        print(f"total: cmoc {tc}  vbcc {tv}  ({100 * tv // tc - 100:+d}%)")


main()
