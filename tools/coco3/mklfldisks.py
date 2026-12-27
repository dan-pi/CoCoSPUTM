#!/usr/bin/env python3
"""Prototype data disks containing unchanged original v3 NN.LFL files.

Monkey Island (--game M) has 000.LFL as file 0 and DISK01-04.LEC as files 1-4,
one to a disk, also unchanged.

The Passport to Adventure sampler (--split-at) has only DISK01.LEC, which is
longer than a disk: it is cut, and each of the disks lfl-disk-1.dsk on is a boot
disk holding one part (build_passport). Otherwise this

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
import v4data

ENTRY = struct.Struct('>BHI')
ROLAND_IDS = range(150, 169)            # Monkey Island's Roland tunes (sound_coco.c)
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


def roland_tunes(game_dir):
    """Monkey Island's Roland upgrade (DISK09.LEC): each tune as the MT-32
    player takes it (a 0, then the track), in the order of ROLAND_IDS; none
    without the file."""
    if not any(p.name.lower() == 'disk09.lec' for p in game_dir.iterdir()):
        return []
    game = v4data.Game(str(game_dir))
    out = []
    for number in ROLAND_IDS:
        block = game.resource('SO', number)
        if not block or block[4:8] != b'RO\xc8\0':
            raise ValueError(f'DISK09.LEC has no Roland tune for sound {number}')
        out.append(block[7:])
    return out


def build(files, game, tracks=80):
    if game not in ('L', 'I', 'M') or tracks not in (40, 80):
        raise ValueError('game must be L, I or M; tracks must be 40 or 80')
    if game == 'M' and sorted(files) != [0, 1, 2, 3, 4]:
        raise ValueError('000.LFL and DISK01.LEC to DISK04.LEC are required')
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
        ENTRY.pack_into(directory, file_id * ENTRY.size, len(disks) + 1, sector, len(data))
        for at in range(0, len(data), 256):
            track, side = divmod(sector // mkdsk.SECTORS, 2)
            current.write_sector(track, side, sector % mkdsk.SECTORS + 1, data[at:at + 256])
            sector += 1
    for i, disk in enumerate(disks, 2):
        label = b'SPUTM' + bytes((2, ord(game), i, len(disks) + 1))
        disk.write_sector(0, 0, 1, label)
    return disks, bytes(directory)


def build_passport(files, game, tracks, cuts, shared, engine, boot_files, extras=()):
    """The Passport sampler: DISK01.LEC cut at `cuts` into one part a disk, and
    every disk a boot disk (engine built with LFL_SPAN).

    Each disk has the same boot files and engine, then 000.LFL and the menu
    (the first `shared` bytes of the .LEC) at the same sectors, then its own
    part. Returns the disks (numbered from 1) and the LFL directory.
    """
    if game != 'M' or sorted(files) != [0, 1]:
        raise ValueError('000.LFL and DISK01.LEC (only) are required')
    if not cuts or not 0 < shared <= cuts[0]:
        raise ValueError('--shared-below must be a room before the first cut')
    mkdsk.TRACKS = tracks
    index, lec = files[0], files[1]
    count = len(cuts) + 1
    copies = (1 << count) - 1

    def boot(directory, number):
        return build_boot(directory, game, count, engine, boot_files, extras, number, copies)

    # where the boot part ends doesn't depend on what the directory says
    _, raw_start, first = boot(bytes(256 * ENTRY.size), 1)
    lec_at = first + (len(index) + 255) // 256
    menu = lec[:(shared + 255) // 256 * 256]
    part_at = lec_at + len(menu) // 256     # disks 2 on: their own part
    edges = [0, *cuts, len(lec)]
    directory = bytearray(256 * ENTRY.size)
    ENTRY.pack_into(directory, 0, 1, first, len(index))
    ENTRY.pack_into(directory, ENTRY.size, 1, lec_at, len(lec))
    ENTRY.pack_into(directory, 5 * ENTRY.size, 1, lec_at, shared)
    for n in range(2, count + 1):           # entries 6 on: where a part takes over
        ENTRY.pack_into(directory, (4 + n) * ENTRY.size, n, part_at, cuts[n - 2])
    disks = []
    for n in range(1, count + 1):
        disk = boot(bytes(directory), n)[0]
        # disk 1's part starts with the menu; the sector a cut falls in is on
        # both disks (v3_lfl_disk.c)
        own = lec[edges[n - 1] // 256 * 256:edges[n]]
        chunks = [(first, index), (lec_at, own)] if n == 1 else \
                 [(first, index), (lec_at, menu), (part_at, own)]
        for sector, data in chunks:
            if sector + (len(data) + 255) // 256 > mkgamedisks.capacity(True, raw_start):
                raise ValueError(f'disk {n} is full')
            for at in range(0, len(data), 256):
                disk.write_sector(*mkgamedisks.raw_sector(True, raw_start, sector + at // 256),
                                  data[at:at + 256])
        disks.append(disk)
    return disks, bytes(directory)


def build_boot(directory, game, disk_count, engine, boot_files, extras=(), number=1,
               copies=0, tunes=0):
    """Build a loader-compatible boot disk with directory as entry 0.

    extras are entries 1.. (the music drivers: AdLib, then MT-32); the loader
    finds the engine images as the last entries. Returns the disk, its
    raw_start and the first free raw sector. copies: mask of the disks that
    hold these entries too (the Passport set). tunes: how many of the last
    extras are Monkey Island's Roland tunes.
    """
    if len(directory) != 256 * ENTRY.size or not boot_files:
        raise ValueError('complete LFL directory and boot file required')
    images = engine['images']
    if not images or len(images) > 237:
        raise ValueError('invalid engine image count')
    disk = mkdsk.Disk()
    mkdsk.format_decb(disk)
    for name, data in boot_files:
        if name.upper() == mkgamedisks.LOADER:
            mkdsk.write_boot_track(disk, data)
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
                                   1, sector, len(data), sum(data) & 0xffff, copies)
        for at in range(0, len(data), 256):
            disk.write_sector(*mkgamedisks.raw_sector(True, raw_start, sector + at // 256), data[at:at + 256])
        sector += needed
    for i in range(dir_sectors):
        disk.write_sector(*mkgamedisks.raw_sector(True, raw_start, 1+i), encoded[i*256:(i+1)*256])
    label = bytearray(256)
    label[:16] = b'SPUTM' + bytes((2, ord(game), number, disk_count)) + struct.pack('>H', count) + bytes((0,0,dir_sectors,raw_start,tunes))
    label[16] = len(images)
    struct.pack_into('>H', label, 17, engine['entry'])
    for i, image in enumerate(images):
        label[19+i] = image['block']
    disk.write_sector(*mkgamedisks.raw_sector(True,raw_start,0), label)
    return disk, raw_start, sector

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
    if a.split_at and not (a.engine and a.shared_below):
        p.error('--split-at goes with --shared-below, --engine and --boot')
    if not a.split_at:
        try:
            disks, directory = build(files, a.game, a.tracks)
        except ValueError as exc:
            p.error(str(exc))
    a.out_dir.mkdir(parents=True, exist_ok=True)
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
        tunes = []
        if a.game == 'M' and not a.split_at and len(extras) == 4:
            tunes = roland_tunes(a.game_dir)
            extras += tunes
    if a.split_at:
        try:
            cuts = room_offsets(files[1], [int(r) for r in a.split_at.split(',')])
            shared = room_offsets(files[1], [a.shared_below])[0]
            disks, directory = build_passport(files, a.game, a.tracks, cuts, shared,
                                              engine, boot_files, extras)
        except (KeyError, ValueError) as exc:
            p.error(str(exc))
        # an earlier build's boot and data disks would pass for part of the set
        for stale in [a.out_dir / 'lfl-boot.dsk', *a.out_dir.glob('lfl-data-*.dsk')]:
            stale.unlink(missing_ok=True)
        for n, disk in enumerate(disks, 1):
            (a.out_dir / f'lfl-disk-{n}.dsk').write_bytes(disk.image())
        print(f'{len(files)} intact files on {len(disks)} disks, each bootable')
    else:
        if a.engine:
            boot = build_boot(directory, a.game, len(disks)+1, engine, boot_files, extras,
                              tunes=len(tunes))[0]
            (a.out_dir / 'lfl-boot.dsk').write_bytes(boot.image())
        for n, disk in enumerate(disks, 2):
            (a.out_dir / f'lfl-data-{n:02}.dsk').write_bytes(disk.image())
        print(f'{len(files)} intact files on {len(disks)} data disks; ' + ('boot image created' if a.engine else 'boot disk not created') +
              (f', with {len(tunes)} Roland tunes' if a.engine and tunes else ''))
    (a.out_dir / 'lfl-directory.bin').write_bytes(directory)
    save = a.out_dir / {'L': 'LOOMSAVE.DSK', 'I': 'INDYSAVE.DSK', 'M': 'MONKSAVE.DSK'}[a.game]
    if a.split_at:                          # the Passport: one for its three games
        save = a.out_dir / 'PASSSAVE.DSK'
    if not save.exists():                   # never overwrite saved games
        save.write_bytes(mkdsk.blank_rsdos())
        print(f'{save}: blank RS-DOS disk for saved games')


if __name__ == '__main__':
    main()
