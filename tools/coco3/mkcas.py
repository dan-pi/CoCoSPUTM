#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Turn a Disk BASIC ML binary into a CoCo cassette image (.cas).

Useful for testing on a CoCo 3 or emulator that has no disk controller ROM:
load with CLOADM and run with EXEC.

Cassette ML files hold a single contiguous memory image, so all segments
of the input binary are merged into one block from the lowest to the
highest address. Gaps between segments are filled with zeros.

Usage: mkcas.py IN.BIN OUT.CAS [NAME]
"""

import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mkdsk import parse_decb_bin  # noqa: E402

LEADER = b"\x55" * 128


def block(kind, payload):
    if len(payload) > 255:
        raise ValueError("cassette block longer than 255 bytes")
    checksum = (kind + len(payload) + sum(payload)) & 0xFF
    return b"\x55\x3C" + bytes([kind, len(payload)]) + payload + bytes([checksum, 0x55])


def build_cas(segments, exec_addr, name):
    segments = [(a, p) for a, p in segments if p]
    start = min(a for a, _ in segments)
    end = max(a + len(p) for a, p in segments)
    image = bytearray(end - start)
    for addr, payload in segments:
        image[addr - start:addr - start + len(payload)] = payload

    header = name.upper()[:8].ljust(8).encode("ascii")
    header += bytes([0x02, 0x00, 0x00])          # ML file, binary, no gaps
    header += struct.pack(">HH", exec_addr, start)

    out = bytearray(LEADER + block(0x00, header) + LEADER)
    for i in range(0, len(image), 255):
        out += block(0x01, bytes(image[i:i + 255]))
    out += block(0xFF, b"")
    return bytes(out), start, end


def main():
    if len(sys.argv) not in (3, 4):
        print(__doc__, file=sys.stderr)
        return 2
    name = sys.argv[3] if len(sys.argv) == 4 else "SPUTM"
    with open(sys.argv[1], "rb") as f:
        segments, exec_addr = parse_decb_bin(f.read())
    data, start, end = build_cas(segments, exec_addr, name)
    with open(sys.argv[2], "wb") as f:
        f.write(data)
    print(f"{sys.argv[2]}: ${start:04X}-${end - 1:04X}, exec ${exec_addr:04X}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
