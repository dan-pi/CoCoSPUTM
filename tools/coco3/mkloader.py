#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Build a Disk BASIC loader that puts a data file into high memory blocks.

Until the engine has its own disk loader (M3), test programs that need
large data use this. The data is split into chunks of up to 18,368 bytes,
so each chunk file fills exactly eight 2,304-byte granules. Each chunk file
(SNDn.BIN) is a Disk BASIC ML binary holding the chunk at $3000 plus a few
bytes of code at $7800 that copy it to its place in physical memory through
slot 4, block by block, and return to BASIC. A BASIC program LOADMs and
EXECs each chunk in turn, then loads and runs the main program.

    mkloader.py DATA OUTDIR FIRST_BLOCK [--prefix SND] [--main SPUTM]

Writes OUTDIR/SND1.BIN... and OUTDIR/PLAY.BAS (ASCII BASIC). Needs lwasm.
Run on the CoCo with: RUN"PLAY"
"""

import argparse
import glob
import os
import subprocess
import sys

CHUNK = 8 * 2304 - 64          # one chunk file = 8 granules
LOAD_ADDR = 0x3000
COPIER_ADDR = 0x7800          # below Disk BASIC's stack (about $7F00 and down)
DISK_BASIC_BLOCK = 0x38         # first block Disk BASIC's own memory uses
assert LOAD_ADDR + CHUNK <= COPIER_ADDR

COPIER = """\
        ORG     ${load:04X}
        INCLUDEBIN "{raw}"
        ORG     ${copier:04X}
start   PSHS    CC
        ORCC    #$50            ; no interrupts while slot 4 is borrowed
        LDA     #${blk:02X}
        STA     $FFA4
        LDX     #${load:04X}
        LDU     #${dest:04X}
        LDY     #{count}
loop    LDA     ,X+
        STA     ,U+
        CMPU    #$A000
        BNE     next
        INC     $FFA4           ; next physical block
        LDU     #$8000
next    LEAY    -1,Y
        BNE     loop
        LDA     #$3C            ; Disk BASIC's block for slot 4
        STA     $FFA4
        PULS    CC,PC
        END     start
"""


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("data")
    ap.add_argument("outdir")
    ap.add_argument("first_block", type=lambda v: int(v, 0))
    ap.add_argument("--prefix", default="SND")
    ap.add_argument("--main", default="SPUTM")
    ap.add_argument("--lwasm", default="lwasm")
    args = ap.parse_args()

    with open(args.data, "rb") as f:
        data = f.read()
    os.makedirs(args.outdir, exist_ok=True)
    for old in glob.glob(os.path.join(args.outdir, f"{args.prefix}*")):
        os.remove(old)
    chunks = [data[i:i + CHUNK] for i in range(0, len(data), CHUNK)]
    if args.first_block + -(-len(data) // 0x2000) > DISK_BASIC_BLOCK:
        print("mkloader: data runs into Disk BASIC's blocks", file=sys.stderr)
        return 1

    lines = []
    for n, chunk in enumerate(chunks, 1):
        name = f"{args.prefix}{n}"
        raw = os.path.join(args.outdir, f"{name}.RAW")
        src = os.path.join(args.outdir, f"{name}.ASM")
        out = os.path.join(args.outdir, f"{name}.BIN")
        with open(raw, "wb") as f:
            f.write(chunk)
        at = (n - 1) * CHUNK
        blk = args.first_block + at // 0x2000
        dest = 0x8000 + at % 0x2000
        with open(src, "w") as f:
            f.write(COPIER.format(load=LOAD_ADDR, raw=os.path.abspath(raw), copier=COPIER_ADDR,
                                  blk=blk, dest=dest, count=len(chunk)))
        subprocess.run([args.lwasm, "--format=decb", "-o", out, src], check=True)
        lines.append(f'{10 * n} LOADM"{name}":EXEC')
    lines.append(f'{10 * (len(chunks) + 1)} LOADM"{args.main}":EXEC')
    with open(os.path.join(args.outdir, "PLAY.BAS"), "w", newline="") as f:
        f.write("\r".join(lines) + "\r")
    last = args.first_block + (len(data) - 1) // 0x2000
    print(f"{len(chunks)} chunks for blocks ${args.first_block:02X}-${last:02X}; run with RUN\"PLAY\"")
    return 0


if __name__ == "__main__":
    sys.exit(main())
