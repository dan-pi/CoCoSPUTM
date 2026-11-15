#!/usr/bin/env python3
"""Reference address layout for a 48-strip, 200-row v3 bitmap window.

Each strip has 128 rows in the first three blocks and 72 rows in the
following two blocks.  Offsets are physical block offsets, not CPU
addresses.  This module does not change the engine's existing layout.
"""

BLOCK_SIZE = 8192
STRIPS = 48
ROWS = 200
UPPER_ROWS = 128
BYTES_PER_ROW = 4
UPPER_STRIP = UPPER_ROWS * BYTES_PER_ROW
LOWER_STRIP = (ROWS - UPPER_ROWS) * BYTES_PER_ROW
LOWER_PER_BLOCK = BLOCK_SIZE // LOWER_STRIP


def address(base_block, strip, row, byte=0):
    """Return (physical block, offset) for one byte of a logical strip."""
    if not 0 <= strip < STRIPS or not 0 <= row < ROWS or not 0 <= byte < BYTES_PER_ROW:
        raise ValueError("strip, row or byte outside v3 bitmap window")
    if row < UPPER_ROWS:
        position = strip * UPPER_STRIP + row * BYTES_PER_ROW + byte
        return base_block + position // BLOCK_SIZE, position % BLOCK_SIZE
    block, index = divmod(strip, LOWER_PER_BLOCK)
    return base_block + 3 + block, index * LOWER_STRIP + (row - UPPER_ROWS) * BYTES_PER_ROW + byte


def self_check():
    """Verify uniqueness, bounds, and the logical strip split exhaustively."""
    used = set()
    for strip in range(STRIPS):
        for row in range(ROWS):
            for byte in range(BYTES_PER_ROW):
                block, offset = address(0, strip, row, byte)
                assert 0 <= block < 5 and 0 <= offset < BLOCK_SIZE
                assert (block, offset) not in used
                used.add((block, offset))
    assert len(used) == 38400
    assert address(0, 15, 127, 3) == (0, 8191)
    assert address(0, 16, 0) == (1, 0)
    assert address(0, 27, 199, 3) == (3, 8063)
    assert address(0, 28, 128) == (4, 0)
    assert address(0, 47, 199, 3) == (4, 5759)
    print('48 strips x 200 rows: 38,400 unique bytes in 5 blocks; boundary checks pass')


if __name__ == '__main__':
    self_check()
