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
from v3data import V3Game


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
    return out, len(game.index['costume']), len(game.index['script']), 0


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('gamedir', help='directory containing original 00.LFL and room files')
    ap.add_argument('outdir')
    ap.add_argument('--game', required=True, choices=('loom', 'indy3'))
    ap.add_argument('--tracks', type=int, choices=(40, 80), default=80)
    ap.add_argument('--engine', help='engine images.json')
    ap.add_argument('--boot', action='append', default=[], metavar='NAME=FILE')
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
    disks, placed, _ = pack.build(args.game, args.gamedir, boot_files=boot,
                                   engine=engine, sounds=False, share=False, walk=False)
    out = Path(args.outdir)
    out.mkdir(parents=True, exist_ok=True)
    for i, data in enumerate(disks, 1):
        path = out / f'{args.game.upper()}{i}.DSK'
        path.write_bytes(data)
        print(path, len(data), 'bytes')
    print(len(placed), 'resources; no converted sound banks')


if __name__ == '__main__':
    main()
