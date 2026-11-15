#!/usr/bin/env python3
"""Prototype random-access SCUMM v3 room strips (not yet a game-disk format).

All integers are big endian. Header: magic V3S1, width, height, strip count
(u16). Entries: image offset, image size, mask offset (u16). Offsets are from
start of resource. Each mask is height raw bytes, one bit per pixel. Image
streams use v3gfx's existing RLE and reset decoder state for every strip.
"""
import struct
import v3gfx

HEADER = struct.Struct('>4sHHH')
ENTRY = struct.Struct('>HHH')
MAGIC = b'V3S1'


def build(rows, mask=None):
    if not rows or not rows[0]:
        raise ValueError('empty room')
    height, width = len(rows), len(rows[0])
    if height > 200 or width > 0xffff or width % 8 or any(len(r) != width for r in rows):
        raise ValueError('invalid room dimensions')
    if any(not isinstance(p, int) or not 0 <= p < 16 for r in rows for p in r):
        raise ValueError('pixels must be four-bit colours')
    if mask is not None and (len(mask) != height or any(len(r) != width for r in mask)
                             or any(p not in (0, 1) for r in mask for p in r)):
        raise ValueError('mask must match room and contain only bits')
    blob, offsets = v3gfx.encode_room_strips(rows)
    count = width // 8
    data = bytearray(HEADER.size + count * ENTRY.size)
    HEADER.pack_into(data, 0, MAGIC, width, height, count)
    for s in range(count):
        start, end = offsets[s:s + 2]
        image_at = len(data)
        data.extend(blob[start:end])
        mask_at = len(data)
        for y in range(height):
            value = 0
            if mask is not None:
                for bit in mask[y][s * 8:s * 8 + 8]:
                    value = (value << 1) | bit
            data.append(value)
        if len(data) > 0xffff:
            raise ValueError('strip resource exceeds 65535-byte disk entry limit')
        ENTRY.pack_into(data, HEADER.size + s * ENTRY.size, image_at, end - start, mask_at)
    return bytes(data)


class Resource:
    def __init__(self, data):
        self.data = bytes(data)
        if len(self.data) > 0xffff:
            raise ValueError('strip resource exceeds 65535-byte disk entry limit')
        if len(self.data) < HEADER.size:
            raise ValueError('truncated header')
        magic, self.width, self.height, self.count = HEADER.unpack_from(self.data)
        table_end = HEADER.size + self.count * ENTRY.size
        if (magic != MAGIC or not self.width or self.width % 8 or
                self.count != self.width // 8 or not 1 <= self.height <= 200 or table_end > len(self.data)):
            raise ValueError('invalid strip resource header')
        self.entries = []
        expected = table_end
        for s in range(self.count):
            image, size, mask = ENTRY.unpack_from(self.data, HEADER.size + s * ENTRY.size)
            if image != expected or not size or mask != image + size or mask + self.height > len(self.data):
                raise ValueError('invalid strip resource entry')
            self.entries.append((image, size, mask))
            expected = mask + self.height
        if expected != len(self.data):
            raise ValueError('trailing strip resource data')

    def strip(self, index):
        if not 0 <= index < self.count:
            raise IndexError('strip outside room')
        image, size, mask = self.entries[index]
        return self.data[image:image + size], self.data[mask:mask + self.height]


def convert_room(game, room_id):
    """Convert a V3Game room; return bytes and whether plane 1 was found.

    No discovered mask plane is represented as zero bytes. Discovery uses
    v3data.room_masks, whose plane-boundary detection is still provisional.
    """
    import v3data
    if game.room_header(room_id) is None:
        raise ValueError('room is not available')
    rows = v3data.room_image(game, room_id)
    planes = v3data.room_masks(game, room_id, most=1)
    return build(rows, planes[0] if planes else None), bool(planes)


def main(argv=None):
    import argparse
    import pathlib
    import v3data
    parser = argparse.ArgumentParser(description='Convert one v3 room to a prototype full-height strip resource')
    parser.add_argument('game_dir', help='directory containing XOR-encoded v3 LFL files')
    parser.add_argument('room', type=int, help='room number')
    parser.add_argument('output', type=pathlib.Path, help='prototype output file')
    args = parser.parse_args(argv)
    game = v3data.V3Game(args.game_dir)
    if not 0 <= args.room < len(game.index['room']):
        parser.error('room number outside room index')
    try:
        data, has_mask = convert_room(game, args.room)
        resource = Resource(data)
    except (ValueError, IndexError, struct.error) as exc:
        parser.error(str(exc))
    args.output.write_bytes(data)
    print(f'room {args.room}: {resource.width}x{resource.height}, {resource.count} strips, '
          f'{len(data)} bytes, mask plane {"present" if has_mask else "absent"}')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
