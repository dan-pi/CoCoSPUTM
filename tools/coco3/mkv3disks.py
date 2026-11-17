#!/usr/bin/env python3
"""Pack original PC EGA v3 LFL resources into SPUTM CoCo disks.

The original files are XOR decoded on the host. Room metadata and costume
words are normalised for the 6809, while v3 image and mask streams and their
little-endian strip tables remain unchanged. This is an experimental graphics
build; sound conversion is not supplied here.
"""
import argparse
import json
from pathlib import Path
import struct

import mkgamedisks as pack
import mkdsk
import adlibsound
import rolandsound
from v3data import V3Game

SOUND_N = 0                      # sound ids the engine knows (the label's byte)
MAX_SOUND = 0x7F                 # (sound_coco.c: ids from 0x7F on are not music)
SOUND_BLOCKS = 6 * 8192          # the sound area holds a sound of this size at most
DRIVER_MAX = 0x1000              # the overlay's room in block $3E from offset $1000


def room_be(data):
    b = bytearray(data)
    if len(b) < 29 or struct.unpack_from('<H', b)[0] != len(b):
        raise ValueError('invalid v3 room resource')
    count = b[20]
    if 29 + count * 4 > len(b):
        raise ValueError('truncated v3 room object tables')
    for offset in (0, 4, 6, 10, 21, 25, 27):
        pack.swap16(b, offset)
    for i in range(count):
        pack.swap16(b, 29 + 2 * i)
    return bytes(b)


def collect_v3(path, sounds=False):
    if sounds:
        raise ValueError('v3 sound packing is not implemented')
    game = V3Game(path)
    if game.magic != 0x100 or len(game.objects) != 1000:
        raise ValueError('unsupported v3 index')
    out = [('room', 0, b''.join(game.objects), 0)]
    for kind in ('room', 'costume', 'script'):
        for rid, (room, _off) in enumerate(game.index[kind]):
            data = game.resource(kind, rid)
            if data is None:
                continue
            if len(data) > 0xff00:
                raise ValueError(f'{kind} {rid} exceeds resource heap limit')
            if kind == 'room':
                if rid >= pack.ROOM_ENTRIES:
                    raise ValueError(f'room {rid} exceeds directory range')
                data = room_be(data)
                room = rid
            elif kind == 'costume':
                data = pack.big_endian_costume(data)
            else:
                data = pack.big_endian_size_only(data)
            out.append((kind, rid, data, room))
    out.sort(key=lambda item: (item[3], item[0], item[1]))
    collect_v3.rooms = {}
    return out, len(game.index['costume']), len(game.index['script']), SOUND_N


def sound_sets(gamedir, game, n, want, roland_dir):
    """The two music sets, a list of n entries each (None where a sound has no
    version): AdLib music in adlibsound.convert's form, and the Roland
    tracks as a byte (1 loops) and the track. A track too big for the sound
    area is left out."""
    adlib, mt32 = [None] * n, [None] * n
    skipped = []

    def put(table, sid, data, what):
        if sid >= n:
            return
        if len(data) > SOUND_BLOCKS:
            skipped.append(f'{what} {sid} ({len(data)} bytes)')
            return
        table[sid] = data

    if 'adlib' in want:
        for sid, a in sorted(adlibsound.load_adlib_v3(gamedir).items()):
            res = adlibsound.convert(a, game)
            if res:
                put(adlib, sid, res, 'AdLib')
    if 'mt32' in want and game in ('loom', 'indy3'):
        for sid, tr in sorted(rolandsound.load_roland(roland_dir or gamedir, 1 if game == 'indy3' else 0).items()):
            p, frames = rolandsound.Player(tr), 0
            while not p.done and not p.loops and frames < 60 * 900:
                p.frame()
                frames += 1
            put(mt32, sid, bytes([1 if p.loops else 0]) + tr, 'MT-32')
    for what in skipped:
        print('too big for the sound area, left out:', what)
    return adlib, mt32


def driver(path, what):
    if not path:
        return None
    data = Path(path).read_bytes()
    if len(data) > DRIVER_MAX:
        raise ValueError(f'{what} driver is {len(data)} bytes (room for {DRIVER_MAX})')
    return data


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('gamedir', help='directory containing original 00.LFL and room files')
    ap.add_argument('outdir')
    ap.add_argument('--game', required=True, choices=('loom', 'indy3'))
    ap.add_argument('--tracks', type=int, choices=(40, 80), default=80)
    ap.add_argument('--engine', help='engine images.json')
    ap.add_argument('--boot', action='append', default=[], metavar='NAME=FILE')
    ap.add_argument('--sounds', default='',
                    help='music sets to pack: adlib, mt32 or adlib,mt32 (Roland: the Loom upgrade rooms, or Indy 3 via mkindymt32.py)')
    ap.add_argument('--roland-dir', help='the directory with the Roland rooms: the Loom upgrade (82-85.LFL) or the output of mkindymt32.py (00.LFL, 88.LFL); default gamedir')
    ap.add_argument('--drv-adlib', help='DRV_ADLIB.BIN (make v3drivers)')
    ap.add_argument('--drv-mt32', help='DRV_MT32.BIN (make v3drivers)')
    args = ap.parse_args()
    mkdsk.TRACKS = args.tracks
    pack.GAME_CODE.update({'loom': b'L', 'indy3': b'I'})
    pack.collect = collect_v3
    pack.room_links = lambda rooms: {}
    boot = []
    for spec in args.boot:
        name, sep, path = spec.partition('=')
        if not sep:
            ap.error('--boot requires NAME=FILE')
        boot.append((name, Path(path).read_bytes()))
    engine = json.loads(Path(args.engine).read_text()) if args.engine else None
    global SOUND_N
    extra, sets = [], ''
    want = [w for w in args.sounds.split(',') if w]
    for w in want:
        if w not in ('adlib', 'mt32'):
            ap.error('--sounds takes adlib and/or mt32')
    if want:
        game = V3Game(args.gamedir)
        SOUND_N = min(MAX_SOUND, max(len(game.index['sound']), 1))
        adlib, mt32 = sound_sets(args.gamedir, args.game, SOUND_N, want, args.roland_dir)
        # the engine's order after the C64 entry: the AdLib set, the MT-32 set,
        # then the two drivers (sound_coco.c: v3_play, v3_driver)
        drv_a = driver(args.drv_adlib, 'AdLib') if any(adlib) else None
        drv_m = driver(args.drv_mt32, 'MT-32') if any(mt32) else None
        for w, tab, drv in (('AdLib', adlib, drv_a), ('MT-32', mt32, drv_m)):
            if any(tab) and not drv:
                print(f'warning: {w} music packed without its driver (--drv-{w.lower().replace("-", "")})')
        extra = adlib + mt32 + [drv_a, drv_m]
        sets = f'; music: AdLib {sum(1 for x in adlib if x)}, MT-32 {sum(1 for x in mt32 if x)} sounds'
    disks, placed, _ = pack.build(args.game, args.gamedir, boot_files=boot,
                                   engine=engine, sounds=False, share=False, walk=False,
                                   extra=extra)
    out = Path(args.outdir)
    out.mkdir(parents=True, exist_ok=True)
    for i, data in enumerate(disks, 1):
        path = out / f'{args.game.upper()}{i}.DSK'
        path.write_bytes(data)
        print(path, len(data), 'bytes')
    print(len(placed), 'resources' + (sets or '; no converted sound banks'))


if __name__ == '__main__':
    main()
