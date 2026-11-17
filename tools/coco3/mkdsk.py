#!/usr/bin/env python3
"""Build Disk BASIC binaries and 40-track double-sided CoCo disk images.

Two subcommands:

  bin  OUT.BIN MAIN.BIN [--segment ADDR FILE]...
       Copy the segments of a Disk BASIC ML binary (as written by CMOC) and
       append raw files as extra segments at the given hex addresses. The
       exec address of MAIN.BIN is kept. Used to ship banked modules inside
       the boot binary for LOADM.

  dsk  OUT.DSK [NAME.EXT=FILE]...
       Write a 40-track double-sided JVC image (18 sectors of 256 bytes per
       track and side) with a 2-byte JVC header that states the geometry.
       Side 0, tracks 0-34, carries a standard Disk BASIC file system so the
       files can be loaded with LOADM; the rest of the disk is left for the
       engine's own raw-sector data. NAME.BAS files are stored as ASCII
       BASIC programs (RUN"NAME"); everything else as ML binaries.

The image layout is track-major: track 0 side 0, track 0 side 1, track 1
side 0, and so on.
"""

import argparse
import struct
import sys

TRACKS = 40
SIDES = 2
SECTORS = 18
SECTOR_SIZE = 256
JVC_HEADER = bytes([SECTORS, SIDES])

DIR_TRACK = 17
FAT_SECTOR = 2
DIR_FIRST_SECTOR = 3
DIR_LAST_SECTOR = 11
GRANULES = 68
SECTORS_PER_GRANULE = 9

FILE_TYPE_BASIC = 0
FILE_TYPE_ML = 2


# ---- Disk BASIC ML binaries -------------------------------------------------

def parse_decb_bin(data):
    """Return ([(addr, bytes)], exec_addr) for a Disk BASIC ML binary."""
    segments = []
    pos = 0
    while True:
        if pos >= len(data):
            raise ValueError("binary ends without a postamble")
        kind = data[pos]
        length, addr = struct.unpack_from(">HH", data, pos + 1)
        pos += 5
        if kind == 0x00:
            segments.append((addr, data[pos:pos + length]))
            pos += length
        elif kind == 0xFF:
            if length != 0:
                raise ValueError("postamble length is not zero")
            return segments, addr
        else:
            raise ValueError(f"unknown block type ${kind:02X} at offset {pos - 5}")


def write_decb_bin(segments, exec_addr):
    out = bytearray()
    for addr, payload in segments:
        if not payload:
            continue
        if addr + len(payload) > 0x10000:
            raise ValueError(f"segment at ${addr:04X} runs past $FFFF")
        out += struct.pack(">BHH", 0x00, len(payload), addr) + payload
    out += struct.pack(">BHH", 0xFF, 0, exec_addr)
    return bytes(out)


def check_overlaps(segments):
    spans = sorted((a, a + len(p)) for a, p in segments if p)
    for (a0, e0), (a1, _e1) in zip(spans, spans[1:]):
        if a1 < e0:
            raise ValueError(f"segments overlap: ${a0:04X}-${e0 - 1:04X} and ${a1:04X}")


# ---- Disk image -------------------------------------------------------------

class Disk:
    def __init__(self):
        self.data = bytearray(b"\xFF" * (TRACKS * SIDES * SECTORS * SECTOR_SIZE))

    @staticmethod
    def offset(track, side, sector):
        if not (0 <= track < TRACKS and 0 <= side < SIDES and 1 <= sector <= SECTORS):
            raise ValueError(f"bad sector t{track} s{side} #{sector}")
        return ((track * SIDES + side) * SECTORS + (sector - 1)) * SECTOR_SIZE

    def write_sector(self, track, side, sector, payload):
        if len(payload) > SECTOR_SIZE:
            raise ValueError("sector payload too long")
        off = self.offset(track, side, sector)
        block = bytes(payload) + b"\x00" * (SECTOR_SIZE - len(payload))
        self.data[off:off + SECTOR_SIZE] = block

    def read_sector(self, track, side, sector):
        off = self.offset(track, side, sector)
        return bytes(self.data[off:off + SECTOR_SIZE])

    def image(self):
        return JVC_HEADER + bytes(self.data)


def granule_location(g):
    """First (track, sector) of a Disk BASIC granule on side 0."""
    track = g // 2
    if track >= DIR_TRACK:
        track += 1
    return track, 1 + (g % 2) * SECTORS_PER_GRANULE


def format_decb(disk):
    fat = bytes([0xFF] * GRANULES)
    disk.write_sector(DIR_TRACK, 0, FAT_SECTOR, fat)
    for s in range(DIR_FIRST_SECTOR, DIR_LAST_SECTOR + 1):
        disk.write_sector(DIR_TRACK, 0, s, b"\xFF" * SECTOR_SIZE)


def split_name(name):
    if "." in name:
        base, ext = name.rsplit(".", 1)
    else:
        base, ext = name, ""
    base, ext = base.upper(), ext.upper()
    if not (1 <= len(base) <= 8) or len(ext) > 3:
        raise ValueError(f"bad Disk BASIC file name: {name}")
    return base.ljust(8).encode("ascii"), ext.ljust(3).encode("ascii")


def add_decb_file(disk, name, payload, file_type=FILE_TYPE_ML, ascii_flag=0x00):
    fat = bytearray(disk.read_sector(DIR_TRACK, 0, FAT_SECTOR)[:GRANULES])
    free = [g for g in range(GRANULES) if fat[g] == 0xFF]

    sectors_needed = max(1, -(-len(payload) // SECTOR_SIZE))
    granules_needed = -(-sectors_needed // SECTORS_PER_GRANULE)
    if granules_needed > len(free):
        raise ValueError(f"{name}: disk full ({granules_needed} granules needed)")
    chain = free[:granules_needed]

    for i, g in enumerate(chain):
        track, first = granule_location(g)
        for s in range(SECTORS_PER_GRANULE):
            idx = i * SECTORS_PER_GRANULE + s
            if idx >= sectors_needed:
                break
            disk.write_sector(track, 0, first + s,
                              payload[idx * SECTOR_SIZE:(idx + 1) * SECTOR_SIZE])
        if i + 1 < len(chain):
            fat[g] = chain[i + 1]
        else:
            fat[g] = 0xC0 | (sectors_needed - i * SECTORS_PER_GRANULE)
    disk.write_sector(DIR_TRACK, 0, FAT_SECTOR, bytes(fat))

    last_bytes = len(payload) - (sectors_needed - 1) * SECTOR_SIZE
    base, ext = split_name(name)
    entry = base + ext + bytes([file_type, ascii_flag, chain[0]]) + struct.pack(">H", last_bytes)
    entry += b"\x00" * (32 - len(entry))

    for s in range(DIR_FIRST_SECTOR, DIR_LAST_SECTOR + 1):
        sector = bytearray(disk.read_sector(DIR_TRACK, 0, s))
        for e in range(SECTOR_SIZE // 32):
            first = sector[e * 32]
            if first in (0x00, 0xFF):
                sector[e * 32:(e + 1) * 32] = entry
                disk.write_sector(DIR_TRACK, 0, s, sector)
                return
            if sector[e * 32:e * 32 + 11] == base + ext:
                raise ValueError(f"{name}: already on disk")
    raise ValueError("directory full")


# ---- Command line -----------------------------------------------------------

def cmd_bin(args):
    with open(args.main, "rb") as f:
        segments, exec_addr = parse_decb_bin(f.read())
    for addr_text, path in args.segment or []:
        with open(path, "rb") as f:
            segments.append((int(addr_text, 16), f.read()))
    check_overlaps(segments)
    with open(args.out, "wb") as f:
        f.write(write_decb_bin(segments, exec_addr))
    return 0


def cmd_dsk(args):
    disk = Disk()
    format_decb(disk)
    for spec in args.files:
        name, _, path = spec.partition("=")
        if not path:
            raise ValueError(f"expected NAME.EXT=FILE, got {spec}")
        with open(path, "rb") as f:
            payload = f.read()
        if name.upper().endswith(".BAS"):
            add_decb_file(disk, name, payload, FILE_TYPE_BASIC, 0xFF)
        else:
            add_decb_file(disk, name, payload)
    with open(args.out, "wb") as f:
        f.write(disk.image())
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_bin = sub.add_parser("bin", help="combine an ML binary with raw segments")
    p_bin.add_argument("out")
    p_bin.add_argument("main")
    p_bin.add_argument("--segment", nargs=2, action="append", metavar=("ADDR", "FILE"))
    p_bin.set_defaults(func=cmd_bin)

    p_dsk = sub.add_parser("dsk", help="write a 40-track double-sided disk image")
    p_dsk.add_argument("out")
    p_dsk.add_argument("files", nargs="*", metavar="NAME.EXT=FILE")
    p_dsk.set_defaults(func=cmd_dsk)

    args = parser.parse_args()
    try:
        return args.func(args)
    except ValueError as e:
        print(f"mkdsk: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
