/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "v3_lfl_banked.h"
#include "map.h"
void fastcopy(void *dst, const void *src, uint16_t n);   /* comp_rows.asm */

#ifndef V3_READ
#define V3_READ(offset) (((const uint8_t *)0x8000)[offset])
#endif
#ifndef V3_WRITE
#define V3_WRITE(offset,value) (((uint8_t *)0x8000)[offset]=(value))
#endif
#define V3_BLOCK_SIZE 0x2000u

uint8_t v3_lfl_copy(uint8_t block, uint16_t offset, uint8_t *dst, uint16_t len)
{
  uint8_t saved;
  uint16_t available, n;
  uint16_t last;
  if (block >= 0x40 || offset >= V3_BLOCK_SIZE) return 0;
  if (!len) return 1;
  last = offset + len - 1;           /* (17 bits; offset is under 8K) */
  if ((uint16_t)block + ((uint8_t)(last >> 8) >> 5) + (last < offset ? 8 : 0) >= 0x40) return 0;
  saved = MAP_MMU(SLOT_DATA0) & 0x3F;
  while (len) {
    MAP_MMU(SLOT_DATA0) = block;
    available = V3_BLOCK_SIZE - offset;
    n = len < available ? len : available;
    len -= n;
    while (n) {
      uint16_t k = n < 512u ? n : 512u;
      fastcopy(dst, (const uint8_t *)0x8000 + offset, k);
      dst += k; offset += k; n -= k;
    }
    offset = 0;
    ++block;
  }
  MAP_MMU(SLOT_DATA0) = saved;
  return 1;
}

