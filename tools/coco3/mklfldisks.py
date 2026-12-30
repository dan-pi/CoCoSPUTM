#!/usr/bin/env python3
# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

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
import passroland
import rolandsound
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


SOUND_OWN = 2 * 0x2000                   # Loom's: memmap.h, SOUND_OWN_BLOCKS and
SOUND_ROOM = 5 * 0x2000                  #  BLK_SOUND_COUNT


def fit_loom_tunes(files, game_dir):
    """Loom's Overture (sound 56 of the Roland upgrade) is 50K, more than the
    engine has for a tune, and two more take room from the costumes: any tune
    like them is rewritten shorter in its place in its file, with the same
    notes (rolandsound.compact)."""
    for number, track in rolandsound.load_roland(str(game_dir)).items():
        if len(track) + 6 <= SOUND_OWN:
            continue
        short = rolandsound.compact(track)
        if len(short) + 6 > SOUND_ROOM:
            print(f'(the tune of sound {number} is too long for the engine: it will not play)')
            continue
        old = bytes(b ^ 0xFF for b in struct.pack('<H', len(track) + 6))
        body = bytes(b ^ 0xFF for b in b'\xC8\0' + track)
        for n in (82, 83, 84, 85):
            at = files.get(n, b'').find(body) - 4
            if at >= 0 and files[n][at:at + 2] == old:
                # (its size stays, as the index and what follows count on it)
                files[n] = files[n][:at + 6] + bytes(b ^ 0xFF for b in short).ljust(len(track), b'\xFF') + files[n][at + 6 + len(track):]
                files[n] = files[n][:at] + bytes(b ^ 0xFF for b in struct.pack('<H', len(short) + 6)) + files[n][at + 2:]
                break
        else:
            raise ValueError(f'sound {number} is not in 82.LFL to 85.LFL')


# what each game needs for an MT-32, and where it comes from (BUILD.md)
ROLAND_FILES = {
    'L': ((82, 83, 84, 85), "Loom's Roland upgrade: 82.LFL to 85.LFL",
          "copy the four files from LucasArts' Roland upgrade in beside the game's"),
    'I': ((88,), "Darasco's Indy 3 music: 88.LFL",
          "use tools/coco3/build_indy3.sh, with his CD32 port's .lha"),
    'M': ((9,), "Monkey Island's Roland upgrade: DISK09.LEC",
          "copy it from LucasArts' upgrade (unzip Monkeyup.exe) in beside the game's"),
}


def roland_notice(game, game_dir):
    """Say plainly whether these disks have MT-32 music, and what is missing."""
    want, what, how = ROLAND_FILES[game]
    names = {p.name.lower() for p in game_dir.iterdir()}
    missing = [n for n in want
               if (f'disk{n:02}.lec' if game == 'M' else f'{n:02}.lfl') not in names]
    if not missing:
        return 'MT-32 music: yes'
    return notice(what, how)


PASS_ROLAND = ("the full games' Roland files: Loom's 82.LFL to 85.LFL, Monkey\n"
               "  Island's DISK09.LEC and Darasco's CD32 port of Indy 3")
PASS_HOW = ("give make the folders they are in, ROLAND_LOOM=, ROLAND_MONKEY= and\n"
            "  ROLAND_INDY3=")


def notice(what, how):
    line = '*' * 72
    return (f'{line}\nNO MT-32 MUSIC on these disks.\n  Missing: {what}\n  To add it, {how},\n'
            f'  and build again (BUILD.md, "Roland MT-32 music").\n'
            f'  Everything else works; the music is the AdLib or PCjr version.\n{line}')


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


def read_order(path):
    """Read LFL file numbers from an order file (# comments and blank lines ignored)."""
    seen, out = set(), []
    for line in path.read_text().splitlines():
        line = line.split('#', 1)[0].strip()
        if not line:
            continue
        for tok in line.split():
            n = int(tok)
            if n not in seen:
                seen.add(n)
                out.append(n)
    return out


def build(files, game, tracks=80, order=None):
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
    sectors = []
    ordered = [fid for fid in (order or ()) if fid in files]
    ordered_set = set(ordered)
    tail = [fid for fid in sorted(files) if fid not in ordered_set]
    for in_order, fid_list in ((True, ordered), (False, tail)):
        for file_id in fid_list:
            data = files[file_id]
            if not 0 <= file_id <= 99 or not data or len(data) > 0xffffffff:
                raise ValueError('invalid LFL number or length')
            needed = (len(data) + 255) // 256
            if needed > capacity - 1:
                raise ValueError(f'{file_id:02}.LFL cannot fit on one data disk')
            target = None
            if not in_order:
                for idx in range(len(disks)):
                    if sectors[idx] + needed <= capacity:
                        target = idx
                        break
            elif disks and sectors[-1] + needed <= capacity:
                target = len(disks) - 1
            if target is None:
                if len(disks) >= 254:
                    raise ValueError('too many data disks')
                disks.append(mkdsk.Disk())
                sectors.append(1)
                target = len(disks) - 1
            current = disks[target]
            sector = sectors[target]
            ENTRY.pack_into(directory, file_id * ENTRY.size, target + 2, sector, len(data))
            for at in range(0, len(data), 256):
                track, side = divmod(sector // mkdsk.SECTORS, 2)
                current.write_sector(track, side, sector % mkdsk.SECTORS + 1, data[at:at + 256])
                sector += 1
            sectors[target] = sector
    for i, disk in enumerate(disks, 2):
        label = b'SPUTM' + bytes((2, ord(game), i, len(disks) + 1))
        disk.write_sector(0, 0, 1, label)
    return disks, bytes(directory)


def build_passport(files, game, tracks, cuts, shared, engine, boot_files, extras=(),
                   tunes=0):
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
        return build_boot(directory, game, count, engine, boot_files, extras, number, copies,
                          tunes)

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


# the engine's own messages (engine_bank.c, savewrite.c, script_v4_menu.c,
# ui_strings.c), none longer than the English. The keys stay: y, S, L and R,
# and the disk's number goes where the 0 is.
GERMAN = {
    'Insert disk 0 and press a key': 'Bitte: Disk 0 einlegen, Taste',
    'Insert an RS-DOS save disk': 'Bitte RS-DOS-Speicherdisk',
    'Save disk error': 'Fehler auf Disk',
    'Save disk full': 'Disk ist voll',
    'Save disk directory full': 'Verzeichnis ist voll',
    'Save disk write-protected': 'Disk hat Schreibschutz',
    '. Press a key': '. Dann Taste',
    'Load which (1-9)?  Saved: ': 'Welches (1-9)?  Belegt:   ',
    'Save as (1-9)?     Used: ': 'Speichern (1-9)? Belegt: ',
    'S:save  L:load  R:restart  other:back': 'S:sichern L:laden R:neu sonst:weiter',
    "Can't save just now. Press a key.": 'Geht gerade nicht. Taste.',
    'Write over that game? (y/n)': 'Ersetzen? (y = ja)',
    'Saving...': 'Sichern..',
    'Saved. Press a key.': 'Fertig. Taste.',
    'No game there. Press a key.': 'Da ist keins. Taste.',
    'Loading...': 'Lade...',
    'Restart from the beginning? (y/n)': 'Von vorn anfangen? (y = ja)',
    'Game paused, press SPACE to continue.': 'Pause.  Weiter mit der Leertaste.',
    'Please Insert Disk %d.  Press RETURN': 'Bitte Disk %d einlegen, dann ENTER',
    'Are you sure you want to restart? (y/n)': 'Wirklich neu starten? (y = ja)',
}


def german_engine(engine):
    """The engine's images with its messages in German."""
    images, left = [], set(GERMAN)
    for image in engine['images']:
        data = pathlib.Path(image['file']).read_bytes()
        for old, new in GERMAN.items():
            if len(new) > len(old):
                raise ValueError(f'{new!r} is longer than {old!r}')
            was = old.encode() + b'\0'
            if was in data:
                data = data.replace(was, new.ljust(len(old)).encode() + b'\0')
                left.discard(old)
        images.append({**image, 'data': data})
    if left:
        raise ValueError(f'the engine has no {sorted(left)}')
    return {**engine, 'images': images}


def build_boot(directory, game, disk_count, engine, boot_files, extras=(), number=1,
               copies=0, tunes=0):
    """Build a loader-compatible boot disk with directory as entry 0.

    extras are entries 1.. (the music drivers: AdLib, then MT-32); the loader
    finds the engine images as the last entries. Returns the disk, its
    raw_start and the first free raw sector. copies: mask of the disks that
    hold these entries too (the Passport set). tunes: how many of the last
    extras are Roland tunes (Monkey Island's, the Passport's).
    """
    if len(directory) != 256 * ENTRY.size or not boot_files:
        raise ValueError('complete LFL directory and boot file required')
    images = engine['images']
    if not images or len(images) > 237:
        raise ValueError('invalid engine image count')
    disk = mkdsk.Disk()
    mkdsk.format_decb(disk)
    for name, data in boot_files:
        if name == boot_files[0][0]:
            mkdsk.write_boot_track(disk, data)
        mkdsk.add_decb_file(disk, name, data)
    fat = disk.read_sector(mkdsk.DIR_TRACK, 0, mkdsk.FAT_SECTOR)[:mkdsk.GRANULES]
    used = [mkdsk.granule_location(g)[0] for g in range(mkdsk.GRANULES) if fat[g] != 0xff]
    raw_start = max([1] + [t + 1 for t in used if t != mkdsk.DIR_TRACK])
    mkgamedisks.reserve_raw_tracks(disk, raw_start)
    count = 1 + len(extras) + len(images)
    dir_sectors = (count * mkgamedisks.ENTRY.size + 255) // 256
    chunks = [directory] + list(extras) + [img.get('data') or pathlib.Path(img['file']).read_bytes() for img in images]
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


def sd_sector_place(index):
    """Map raw sector index on a single-image SD disk (sectors 0..629 on Side 1
    tracks 0..34; 630+ linearly from Track 35 Side 0 onward)."""
    split = 35 * mkdsk.SECTORS
    if index < split:
        return index // mkdsk.SECTORS, 1, (index % mkdsk.SECTORS) + 1
    lsn = index + split
    return lsn // (mkdsk.SIDES * mkdsk.SECTORS), (lsn // mkdsk.SECTORS) % mkdsk.SIDES, (lsn % mkdsk.SECTORS) + 1


def build_sd(files, game, engine, boot_files, extras=(), tunes=0):
    """Pack boot + engine + all LFL/LEC files into one CoCoSDC .DSK image."""
    images = engine['images']
    if not images or len(images) > 237:
        raise ValueError('invalid engine image count')
    directory = bytearray(256 * ENTRY.size)
    count = 1 + len(extras) + len(images)
    dir_sectors = (count * mkgamedisks.ENTRY.size + 255) // 256
    img_bytes = [img.get('data') or pathlib.Path(img['file']).read_bytes() for img in images]
    chunks = [bytes(directory)] + list(extras) + img_bytes
    boot_end = 1 + dir_sectors + sum((len(c) + 255) // 256 for c in chunks)
    sector = max(boot_end, 35 * mkdsk.SECTORS)
    lfl_chunks = []
    for n in sorted(files):
        data = files[n]
        ENTRY.pack_into(directory, n * ENTRY.size, 1, sector, len(data))
        lfl_chunks.append((sector, data))
        sector += (len(data) + 255) // 256
    chunks[0] = bytes(directory)
    end_lsn = sector + 35 * mkdsk.SECTORS
    total_tracks = max(80, (end_lsn + mkdsk.SIDES * mkdsk.SECTORS - 1) // (mkdsk.SIDES * mkdsk.SECTORS))
    disk = mkdsk.Disk(tracks=total_tracks)
    mkdsk.format_decb(disk)
    for name, data in boot_files:
        if name == boot_files[0][0]:
            mkdsk.write_boot_track(disk, data)
        mkdsk.add_decb_file(disk, name, data)
    encoded = bytearray(dir_sectors * 256)
    boot_sec = 1 + dir_sectors
    for i, data in enumerate(chunks):
        if not data or len(data) > 65535:
            raise ValueError(f'boot entry {i} invalid size')
        mkgamedisks.ENTRY.pack_into(encoded, i * mkgamedisks.ENTRY.size,
                                   1, boot_sec, len(data), sum(data) & 0xffff, 0)
        for at in range(0, len(data), 256):
            disk.write_sector(*sd_sector_place(boot_sec + at // 256), data[at:at + 256])
        boot_sec += (len(data) + 255) // 256
    for i in range(dir_sectors):
        disk.write_sector(*sd_sector_place(1 + i), encoded[i * 256:(i + 1) * 256])
    for start_sec, data in lfl_chunks:
        for at in range(0, len(data), 256):
            disk.write_sector(*sd_sector_place(start_sec + at // 256), data[at:at + 256])
    label = bytearray(256)
    label[:16] = (b'SPUTM' + bytes((2, ord(game), 1, 1))
                  + struct.pack('>H', count) + bytes((0, 0, dir_sectors, 35, tunes)))
    label[16] = len(images)
    struct.pack_into('>H', label, 17, engine['entry'])
    for i, image in enumerate(images):
        label[19 + i] = image['block']
    disk.write_sector(*sd_sector_place(0), label)
    return disk, bytes(directory), total_tracks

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
    p.add_argument('--roland', nargs=3, metavar=('LOOM', 'MONKEY', 'INDY3'),
                   help='with --split-at: the full games\' Roland files, for MT-32 music '
                        '(passroland.py)')
    p.add_argument('--german', type=pathlib.Path, metavar='DIR',
                   help='with --split-at: the German edition (passgerman.py): the last disk '
                        'in German too')
    p.add_argument('--order', type=pathlib.Path,
                   help='pack LFL files in this order first (minimizes disk swaps)')
    p.add_argument('--engine', type=pathlib.Path, help='optional engine images.json')
    p.add_argument('--boot', action='append', default=[], metavar='NAME=FILE')
    p.add_argument('--drv-adlib', type=pathlib.Path, help='DRV_ADLIB.BIN (boot entry 1)')
    p.add_argument('--drv-mt32', type=pathlib.Path, help='DRV_MT32.BIN (boot entry 2)')
    p.add_argument('--drv-opl', type=pathlib.Path, help='DRV_OPL.BIN (boot entry 3)')
    p.add_argument('--drv-sfx', type=pathlib.Path, help='DRV_SFX.BIN (boot entry 4)')
    p.add_argument('--drv-pcjr', type=pathlib.Path, help='DRV_PCJR.BIN (boot entry 5)')
    p.add_argument('--sd', action='store_true',
                   help='pack everything into one CoCoSDC LBA .DSK image (lfl-sd.dsk)')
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
    if a.game == 'L':
        fit_loom_tunes(files, a.game_dir)
    if a.sd and not a.engine:
        p.error('--sd requires --engine and --boot')
    if not a.split_at and not a.sd:
        try:
            order = read_order(a.order) if a.order else None
            disks, directory = build(files, a.game, a.tracks, order=order)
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
            if not a.drv_sfx:
                p.error('--drv-pcjr goes with --drv-sfx')
            extras.append(a.drv_pcjr.read_bytes())
        tunes = []
        if a.game == 'M' and len(extras) == 5:
            if a.split_at and a.roland and not all(a.roland):
                p.error('the Passport needs all three: ROLAND_LOOM, ROLAND_MONKEY and ROLAND_INDY3')
            if a.split_at and a.roland:
                try:
                    tunes = passroland.pass_tracks(*a.roland)
                except (OSError, KeyError, ValueError) as exc:
                    p.error(f'--roland: {exc}')
            elif not a.split_at:
                tunes = roland_tunes(a.game_dir)
            extras += tunes
    if a.sd:
        disk, directory, total_tracks = build_sd(files, a.game, engine, boot_files, extras, len(tunes))
        (a.out_dir / 'lfl-sd.dsk').write_bytes(disk.image())
        print(f'{len(files)} intact files in one SD image ({total_tracks} tracks, '
              f'{len(disk.data) // 1024} KiB)' +
              (f', with {len(tunes)} Roland tunes' if tunes else ''))
    elif a.split_at:
        try:
            cuts = room_offsets(files[1], [int(r) for r in a.split_at.split(',')])
            shared = room_offsets(files[1], [a.shared_below])[0]
            disks, directory = build_passport(files, a.game, a.tracks, cuts, shared,
                                              engine, boot_files, extras, len(tunes))
            if a.german:
                names = {q.name.upper(): q for q in a.german.iterdir()}
                other = {0: names['000.LFL'].read_bytes(), 1: names['DISK01.LEC'].read_bytes()}
                if other[0] != files[0] or len(other[1]) != len(files[1]) \
                        or [*cuts, shared] != room_offsets(
                            other[1], [*map(int, a.split_at.split(',')), a.shared_below]):
                    raise ValueError('--german is not of this edition (V3_GAMEDIR is its english)')
                german = build_passport(other, a.game, a.tracks, cuts, shared,
                                        german_engine(engine), boot_files, extras, len(tunes))[0][-1]
        except (KeyError, ValueError) as exc:
            p.error(str(exc))
        # an earlier build's boot and data disks would pass for part of the set
        for stale in [a.out_dir / 'lfl-boot.dsk', *a.out_dir.glob('lfl-data-*.dsk')]:
            stale.unlink(missing_ok=True)
        for n, disk in enumerate(disks, 1):
            (a.out_dir / f'lfl-disk-{n}.dsk').write_bytes(disk.image())
        name = a.out_dir / f'lfl-disk-{len(disks)}-german.dsk'
        name.unlink(missing_ok=True)
        if a.german:
            name.write_bytes(german.image())
            print(f'{name}: German, in place of disk {len(disks)}')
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
    if a.sd:
        disk, directory, total_tracks = build_sd(files, a.game, engine, boot_files, extras, len(tunes))
        (a.out_dir / 'lfl-sd.dsk').write_bytes(disk.image())
        print(f'{len(files)} intact files in one SD image ({total_tracks} tracks, '
              f'{len(disk.data) // 1024} KiB)' +
              (f', with {len(tunes)} Roland tunes' if tunes else ''))
    elif a.split_at:
        print('MT-32 music: yes' if a.engine and tunes else notice(PASS_ROLAND, PASS_HOW))
    else:
        print(roland_notice(a.game, a.game_dir))
    save = a.out_dir / {'L': 'LOOMSAVE.DSK', 'I': 'INDYSAVE.DSK', 'M': 'MONKSAVE.DSK'}[a.game]
    if a.sd:
        disk, directory, total_tracks = build_sd(files, a.game, engine, boot_files, extras, len(tunes))
        (a.out_dir / 'lfl-sd.dsk').write_bytes(disk.image())
        print(f'{len(files)} intact files in one SD image ({total_tracks} tracks, '
              f'{len(disk.data) // 1024} KiB)' +
              (f', with {len(tunes)} Roland tunes' if tunes else ''))
    elif a.split_at:                          # the Passport: one for its three games
        save = a.out_dir / 'PASSSAVE.DSK'
    if not save.exists():                   # never overwrite saved games
        save.write_bytes(mkdsk.blank_rsdos())
        print(f'{save}: blank RS-DOS disk for saved games')


if __name__ == '__main__':
    main()
