#!/usr/bin/env python3
"""SPUTM-CoCo engine images (milestone M5).

Cuts the linked engine (build/coco3/m5/engine.bin, a Disk BASIC binary with
overlapping segments for the banks, and its map) into the memory blocks the
loader puts in place:

    slot 0  $0000-$1FFF  low code and data                   -> block $39
    slot 3  $6000-$7FFF  fixed code                          -> block $3B
    slot 7  $E000-$FDFF  data (the constant page is left alone) -> block $3F
    banks 0-4 $2000-$5FFF banked code                      -> blocks $18+2n, +1
    bank 5: v2 xSID at $3D-$3E; bank 6: v3 auxiliaries at $3C-$3D

Blocks $39, $3B and $3F are Disk BASIC's own; the loader runs from $3A and
never returns to BASIC. Uninitialised data (bss) is not in the file: the
images are zero there, and CMOC's start-up clears bss anyway.

    engineimg.py engine.bin engine.map OUTDIR      writes OUTDIR/images.json
                                                    and one .img per block set

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import json
import os
import re
import sys

from check_engine_map import check_map

LOW_BLOCK = 0x39
FIXED_BLOCK = 0x3B
DATA_BLOCK = 0x3F
FIRST_BANK_BLOCK = 0x18
WINDOW = 0x2000
BANK_SIZE = 0x4000


def segments(path):
    data = open(path, "rb").read()
    i, out, entry = 0, [], None
    while i < len(data):
        kind = data[i]
        n = int.from_bytes(data[i + 1:i + 3], "big")
        addr = int.from_bytes(data[i + 3:i + 5], "big")
        if kind == 0x00:
            out.append((addr, data[i + 5:i + 5 + n]))
            i += 5 + n
        elif kind == 0xFF:
            entry = addr
            break
        else:
            raise ValueError(f"bad segment byte {kind:#x} at {i}")
    return out, entry


def section_lengths(map_path):
    """[(section, load address, length)] in link order."""
    out = []
    for line in open(map_path):
        m = re.match(r"Section: (\S+) \((\S+)\) load at ([0-9A-F]+), length ([0-9A-F]+)", line)
        if m:
            out.append((m.group(1), int(m.group(3), 16), int(m.group(4), 16)))
    return out


def build(bin_path, map_path):
    check_map(map_path)                 # includes bss, absent from the binary
    segs, entry = segments(bin_path)
    secs = section_lengths(map_path)
    bank5_block = 0x3D              # (banklink writes l/blocks.json when it is elsewhere)
    try:
        bank5_block = json.load(open(os.path.join(os.path.dirname(map_path), "l", "blocks.json")))["bank5"]
    except (OSError, ValueError, KeyError):
        pass
    bank_len = {}
    for name, _a, n in secs:
        m = re.match(r"code_b(\d+)$", name)
        if m:
            bank_len[int(m.group(1))] = bank_len.get(int(m.group(1)), 0) + n
    low = bytearray(0x2000)
    fixed = bytearray(0x2000)
    data = bytearray(0x1E00)
    banks = {b: bytearray(BANK_SIZE) for b in bank_len}
    order = sorted(bank_len)
    filled = {b: 0 for b in bank_len}
    cur = 0
    for addr, payload in segs:
        end = addr + len(payload)
        if addr >= 0xE000:
            if end > 0xFE00:
                raise ValueError("data runs into the constant page")
            data[addr - 0xE000:end - 0xE000] = payload
        elif 0x6000 <= addr < 0x8000:
            if end > 0x8000:
                raise ValueError(f"fixed code runs past $7FFF (to ${end:04X})")
            fixed[addr - 0x6000:end - 0x6000] = payload
        elif addr < 0x2000:
            if end > 0x2000:
                raise ValueError(f"low code runs past $1FFF (to ${end:04X})")
            low[addr:end] = payload
        elif WINDOW <= addr < WINDOW + BANK_SIZE:
            # banks overlap: they come in link order, each its own length
            while cur < len(order) and filled[order[cur]] >= bank_len[order[cur]]:
                cur += 1
            b = order[cur]
            if end > WINDOW + BANK_SIZE:
                raise ValueError(f"bank {b} is larger than 16K")
            banks[b][addr - WINDOW:end - WINDOW] = payload
            filled[b] += len(payload)
        else:
            raise ValueError(f"segment at ${addr:04X} is outside every area")
    for b in order:
        if filled[b] != bank_len[b]:
            raise ValueError(f"bank {b}: {filled[b]} bytes found, map says {bank_len[b]}")
    images = [("low", LOW_BLOCK, bytes(low)), ("fixed", FIXED_BLOCK, bytes(fixed)),
              ("data", DATA_BLOCK, bytes(data))]
    for b in order:
        start = min(a for name, a, _n in secs if name == f"code_b{b}")
        used = max(start - WINDOW + bank_len[b], 1)
        images.append((f"bank{b}", bank5_block if b == 5 else 0x3C if b == 6 else FIRST_BANK_BLOCK + 2 * b, bytes(banks[b][:used])))
    return images, entry


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        return 1
    images, entry = build(sys.argv[1], sys.argv[2])
    out = sys.argv[3]
    for extra in sys.argv[4:]:          # NAME=FILE@BLOCK: data for a block of its own
        name, _, rest = extra.partition("=")     # NAME=FILE@+OFFSET: into image NAME there
        path, _, where = rest.rpartition("@")
        with open(path, "rb") as f:
            data = f.read()
        if where.startswith("+"):
            i = next(i for i, image in enumerate(images) if image[0] == name)
            offset, (_n, block, image) = int(where, 0), images[i]
            if len(image) > offset:
                raise ValueError(f"{name} runs into what goes at its ${offset:X}")
            images[i] = (name, block, image.ljust(offset, b"\0") + data)
        else:
            images.append((name, int(where, 0), data))
    os.makedirs(out, exist_ok=True)
    table = []
    for name, block, payload in images:
        path = os.path.join(out, name + ".img")
        with open(path, "wb") as f:
            f.write(payload)
        table.append({"name": name, "block": block, "file": path, "length": len(payload)})
        print(f"{name:6s} -> block ${block:02X}, {len(payload):,} bytes")
    with open(os.path.join(out, "images.json"), "w") as f:
        json.dump({"entry": entry, "images": table}, f, indent=1)
    print(f"entry ${entry:04X}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
