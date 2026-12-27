#!/usr/bin/env python3
"""Prototype data disks containing unchanged original v3 NN.LFL files.

Monkey Island (--game M) has 000.LFL as file 0 and DISK01-04.LEC as files 1-4,
one to a disk, also unchanged. The Passport to Adventure sampler (--split-at) has
only DISK01.LEC, which is longer than a disk and runs on to the next.

Writes data disks numbered from 2 and a separate 256-entry LFL directory;
with --engine/--boot also the boot disk (the directory is its entry 0, then
the music drivers if given, then the engine images).
Each directory entry is >BHI: disk number (zero means missing), first raw
sector, full 32-bit byte length. The first sector of each disk is its label;
files occupy contiguous logical raw sectors, padded only at the end.
"""
import argparse
import pathlib
import json
import re
import struct
import mkdsk
import mkgamedisks

ENTRY = struct.Struct('>BHI')
NAME = re.compile(r'^(\d{2})\.lfl$', re.IGNORECASE)
MONKEY = re.compile(r'^(?:(000)\.lfl|disk(0[1-4])\.lec)$', re.IGNORECASE)


def room_offsets(lec, rooms):
    """Where each of `rooms` starts in a .LEC (XOR $69): its LF block."""
    data = bytes(b ^ 0x69 for b in lec)
    found = {}

    def walk(start, end):
        while start + 6 <= end:
            size, tag = int.from_bytes(data[start:start + 4], 'little'), data[start + 4:start + 6]
            if size < 6:
                break
            if tag == b'LE':
                walk(start + 6, start + size)
            elif tag == b'LF':
                found[int.from_bytes(data[start + 6:start + 8], 'little')] = start
            start += size

    walk(0, len(data))
    missing = [r for r in rooms if r not in found]
    if missing:
        raise ValueError(f'no room {missing} in the .LEC')
    return [found[r] for r in rooms]


def build(files, game, tracks=80, cuts=(), shared=0):
    if game not in ('L', 'I', 'M') or tracks not in (40, 80):
        raise ValueError('game must be L, I or M; tracks must be 40 or 80')
    if game == 'M' and sorted(files) != ([0, 1] if cuts else [0, 1, 2, 3, 4]):
        raise ValueError('000.LFL and DISK01.LEC to DISK0%d.LEC are required' % (1 if cuts else 4))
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
        if file_id == 1 and cuts:
            # one part to a disk, each a whole number of sectors; the sector a
            # cut falls in goes on both (v3_lfl_disk.c, LFL_SPAN)
            edges = [0, *cuts, len(data)]
            parts = [data[a // 256 * 256:b] for a, b in zip(edges, edges[1:])]
            # the first `shared` bytes (the menu) go on every disk
            common = data[:(shared + 255) // 256 * 256]
        elif needed > capacity - 1:
            raise ValueError(f'{file_id:02}.LFL cannot fit on one data disk')
        else:
            parts = [data]
        entry = None
        for number, part in enumerate(parts):
            count = (len(part) + 255) // 256
            if count > capacity - 1:
                raise ValueError(f'part {number + 1} of file {file_id} does not fit a disk')
            if number or sector + count > capacity:
                if len(disks) >= 254:
                    raise ValueError('too many data disks')
                current = mkdsk.Disk()
                disks.append(current)
                sector = 1
                if number and shared:
                    if count + (len(common) + 255) // 256 > capacity - 1:
                        raise ValueError(f'part {number + 1} of file {file_id} does not fit a disk')
                    for at in range(0, len(common), 256):
                        track, side = divmod(sector // mkdsk.SECTORS, 2)
                        current.write_sector(track, side, sector % mkdsk.SECTORS + 1,
                                             common[at:at + 256])
                        sector += 1
                    ENTRY.pack_into(directory, 5 * ENTRY.size, 2, 1, shared)
            if entry is None:
                entry = (len(disks) + 1, sector)
            else:                       # entries 6 and 7: where a part takes over
                ENTRY.pack_into(directory, (5 + number) * ENTRY.size,
                                len(disks) + 1, sector, cuts[number - 1])
            for at in range(0, len(part), 256):
                track, side = divmod(sector // mkdsk.SECTORS, 2)
                current.write_sector(track, side, sector % mkdsk.SECTORS + 1, part[at:at + 256])
                sector += 1
        ENTRY.pack_into(directory, file_id * ENTRY.size, *entry, len(data))
    for i, disk in enumerate(disks, 2):
        label = b'SPUTM' + bytes((2, ord(game), i, len(disks) + 1))
        disk.write_sector(0, 0, 1, label)
    return disks, bytes(directory)



def build_boot(directory, game, disk_count, engine, boot_files, extras=()):
    """Build a loader-compatible boot disk with directory as entry 0.

    extras are entries 1.. (the music drivers: AdLib, then MT-32); the loader
    finds the engine images as the last entries.
    """
    if len(directory) != 256 * ENTRY.size or not boot_files:
        raise ValueError('complete LFL directory and boot file required')
    images = engine['images']
    if not images or len(images) > 237:
        raise ValueError('invalid engine image count')
    disk = mkdsk.Disk()
    mkdsk.format_decb(disk)
    for name, data in boot_files:
        mkdsk.add_decb_file(disk, name, data)
    fat = disk.read_sector(mkdsk.DIR_TRACK, 0, mkdsk.FAT_SECTOR)[:mkdsk.GRANULES]
    used = [mkdsk.granule_location(g)[0] for g in range(mkdsk.GRANULES) if fat[g] != 0xff]
    raw_start = max([1] + [t + 1 for t in used if t != mkdsk.DIR_TRACK])
    mkgamedisks.reserve_raw_tracks(disk, raw_start)
    count = 1 + len(extras) + len(images)
    dir_sectors = (count * mkgamedisks.ENTRY.size + 255) // 256
    chunks = [directory] + list(extras) + [pathlib.Path(img['file']).read_bytes() for img in images]
    encoded = bytearray(dir_sectors * 256)
    sector = 1 + dir_sectors
    for i, data in enumerate(chunks):
        needed = (len(data) + 255) // 256
        if not data or len(data) > 65535 or sector + needed > mkgamedisks.capacity(True, raw_start):
            raise ValueError('boot directory or engine images do not fit')
        mkgamedisks.ENTRY.pack_into(encoded, i * mkgamedisks.ENTRY.size,
                                   1, sector, len(data), sum(data) & 0xffff, 0)
        for at in range(0, len(data), 256):
            disk.write_sector(*mkgamedisks.raw_sector(True, raw_start, sector + at // 256), data[at:at + 256])
        sector += needed
    for i in range(dir_sectors):
        disk.write_sector(*mkgamedisks.raw_sector(True, raw_start, 1+i), encoded[i*256:(i+1)*256])
    label = bytearray(256)
    label[:16] = b'SPUTM' + bytes((2, ord(game), 1, disk_count)) + struct.pack('>H', count) + bytes((0,0,dir_sectors,raw_start,0))
    label[16] = len(images)
    struct.pack_into('>H', label, 17, engine['entry'])
    for i, image in enumerate(images):
        label[19+i] = image['block']
    disk.write_sector(*mkgamedisks.raw_sector(True,raw_start,0), label)
    return disk

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('game_dir', type=pathlib.Path)
    p.add_argument('out_dir', type=pathlib.Path)
    p.add_argument('--game', choices=('L', 'I', 'M'), required=True)
    p.add_argument('--tracks', type=int, choices=(40, 80), default=80)
    p.add_argument('--split-at', metavar='ROOMS',
                   help='Passport to Adventure: DISK01.LEC only, a new data disk from each '
                        'of these rooms, e.g. 36,46 (the engine must be built with PASS=1)')
    p.add_argument('--shared-below', type=int, metavar='ROOM',
                   help='with --split-at: what comes before ROOM goes on every data disk')
    p.add_argument('--engine', type=pathlib.Path, help='optional engine images.json')
    p.add_argument('--boot', action='append', default=[], metavar='NAME=FILE')
    p.add_argument('--drv-adlib', type=pathlib.Path, help='DRV_ADLIB.BIN (boot entry 1)')
    p.add_argument('--drv-mt32', type=pathlib.Path, help='DRV_MT32.BIN (boot entry 2)')
    p.add_argument('--drv-opl', type=pathlib.Path, help='DRV_OPL.BIN (boot entry 3)')
    p.add_argument('--drv-sfx', type=pathlib.Path, help='DRV_SFX.BIN (boot entry 4)')
    p.add_argument('--drv-pcjr', type=pathlib.Path, help='DRV_PCJR.BIN (boot entry 5)')
    a = p.parse_args()
    if bool(a.engine) != bool(a.boot):
        p.error('--engine and at least one --boot must be given together')
    files = {}
    for path in a.game_dir.iterdir():
        match = (MONKEY if a.game == 'M' else NAME).match(path.name)
        if match and path.is_file():
            n = int(match.group(match.lastindex))
            if n in files:
                p.error(f'duplicate LFL {n:02}')
            files[n] = path.read_bytes()
    try:
        cuts = room_offsets(files[1], [int(r) for r in a.split_at.split(',')]) if a.split_at else ()
        shared = room_offsets(files[1], [a.shared_below])[0] if cuts and a.shared_below else 0
        disks, directory = build(files, a.game, a.tracks, cuts, shared)
    except ValueError as exc:
        p.error(str(exc))
    a.out_dir.mkdir(parents=True, exist_ok=True)
    (a.out_dir / 'lfl-directory.bin').write_bytes(directory)
    if a.engine:
        boot_files = []
        for item in a.boot:
            name, sep, filename = item.partition('=')
            if not sep:
                p.error('--boot must have NAME=FILE form')
            boot_files.append((name, pathlib.Path(filename).read_bytes()))
        engine = json.loads(a.engine.read_text())
        if bool(a.drv_adlib) != bool(a.drv_mt32):
            p.error('--drv-adlib and --drv-mt32 go together')
        extras = [a.drv_adlib.read_bytes(), a.drv_mt32.read_bytes()] if a.drv_adlib else []
        if a.drv_opl:
            if not a.drv_adlib:
                p.error('--drv-opl goes with --drv-adlib and --drv-mt32')
            extras.append(a.drv_opl.read_bytes())
        if a.drv_sfx:
            if not a.drv_opl:
                p.error('--drv-sfx goes with the other drivers')
            extras.append(a.drv_sfx.read_bytes())
        if a.drv_pcjr:
            if not a.drv_sfx and a.game != 'M':   # (Monkey: entry 4, no effect player)
                p.error('--drv-pcjr goes with --drv-sfx')
            extras.append(a.drv_pcjr.read_bytes())
        boot = build_boot(directory, a.game, len(disks)+1, engine, boot_files, extras)
        (a.out_dir / 'lfl-boot.dsk').write_bytes(boot.image())
    for n, disk in enumerate(disks, 2):
        (a.out_dir / f'lfl-data-{n:02}.dsk').write_bytes(disk.image())
    print(f'{len(files)} intact files on {len(disks)} data disks; ' + ('boot image created' if a.engine else 'boot disk not created'))


if __name__ == '__main__':
    main()
