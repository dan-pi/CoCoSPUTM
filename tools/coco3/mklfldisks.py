#!/usr/bin/env python3
"""Prototype data disks containing unchanged original v3 NN.LFL files.

Writes data disks numbered from 2 and a separate 256-entry LFL directory.
This does not produce a boot disk or install the directory in the engine.
Each directory entry is >BHI: disk number (zero means missing), first raw
sector, full 32-bit byte length. The first sector of each disk is its label;
files occupy contiguous logical raw sectors, padded only at the end.
"""
import argparse
import pathlib
import re
import struct
import mkdsk

ENTRY = struct.Struct('>BHI')
NAME = re.compile(r'^(\d{2})\.lfl$', re.IGNORECASE)


def build(files, game, tracks=80):
    if game not in ('L', 'I') or tracks not in (40, 80):
        raise ValueError('game must be L or I; tracks must be 40 or 80')
    if not files or 0 not in files:
        raise ValueError('00.LFL is required')
    mkdsk.TRACKS = tracks
    capacity = tracks * mkdsk.SIDES * mkdsk.SECTORS
    directory = bytearray(256 * ENTRY.size)
    disks = []
    current = None
    sector = capacity
    for file_id, data in sorted(files.items()):
        if not 0 <= file_id <= 99 or not data or len(data) > 0xffffffff:
            raise ValueError('invalid LFL number or length')
        needed = (len(data) + 255) // 256
        if needed > capacity - 1:
            raise ValueError(f'{file_id:02}.LFL cannot fit on one data disk')
        if sector + needed > capacity:
            if len(disks) >= 254:
                raise ValueError('too many data disks')
            current = mkdsk.Disk()
            disks.append(current)
            sector = 1
        disk_num = len(disks) + 1
        ENTRY.pack_into(directory, file_id * ENTRY.size, disk_num, sector, len(data))
        for at in range(0, len(data), 256):
            raw = sector + at // 256
            track, side = divmod(raw // mkdsk.SECTORS, 2)
            current.write_sector(track, side, raw % mkdsk.SECTORS + 1, data[at:at + 256])
        sector += needed
    for i, disk in enumerate(disks, 2):
        label = b'SPUTM' + bytes((2, ord(game), i, len(disks) + 1))
        disk.write_sector(0, 0, 1, label)
    return disks, bytes(directory)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('game_dir', type=pathlib.Path)
    p.add_argument('out_dir', type=pathlib.Path)
    p.add_argument('--game', choices=('L', 'I'), required=True)
    p.add_argument('--tracks', type=int, choices=(40, 80), default=80)
    a = p.parse_args()
    files = {}
    for path in a.game_dir.iterdir():
        match = NAME.match(path.name)
        if match and path.is_file():
            n = int(match.group(1))
            if n in files:
                p.error(f'duplicate LFL {n:02}')
            files[n] = path.read_bytes()
    try:
        disks, directory = build(files, a.game, a.tracks)
    except ValueError as exc:
        p.error(str(exc))
    a.out_dir.mkdir(parents=True, exist_ok=True)
    (a.out_dir / 'lfl-directory.bin').write_bytes(directory)
    for n, disk in enumerate(disks, 2):
        (a.out_dir / f'lfl-data-{n:02}.dsk').write_bytes(disk.image())
    print(f'{len(files)} intact files on {len(disks)} data disks; boot disk not created')


if __name__ == '__main__':
    main()
