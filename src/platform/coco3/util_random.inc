/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

uint8_t util_random(void)
{
  static uint16_t lfsr = 0xACE1;
  uint8_t i;
  for (i = 0; i < 8; ++i) {          /* 16-bit Galois LFSR, a byte at a time */
    uint8_t lsb = (uint8_t)(lfsr & 1);
    lfsr >>= 1;
    if (lsb) {
      lfsr ^= 0xB400;
    }
  }
  return (uint8_t)(lfsr ^ frame_counter);
}
