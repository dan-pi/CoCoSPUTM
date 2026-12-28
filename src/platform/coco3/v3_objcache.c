/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* See v3_objcache.h. The cache is the unused tail of screen B (rows 200 on,
 * 6K): one page of keys, then 23 slots of a page each, replaced in turn. */
#include <string.h>
#include "memmap.h"
#include "map.h"
#include "v3_lfl_banked.h"
#include "v3_objcache.h"

#define OC_BLK    (BLK_SCREEN_B + SCREEN_BLOCKS - 1)
#define OC_AT     0x0800u
#define OC_SLOTS  23
#define KEY_LEN   8               /* image_at, offset, block, strip, height, has */
#define KEYS_LEN  (OC_SLOTS * KEY_LEN)

#define OC_KEYS   ((uint8_t *)(0x8000u + OC_AT))
#define OC_NEXT   (*(uint8_t *)(0x8000u + OC_AT + KEYS_LEN))

uint8_t v3_objcache_get(uint8_t block, uint16_t offset, uint16_t image_at,
                        uint8_t strip, uint8_t height, uint8_t *image,
                        uint8_t *mask, uint8_t *keys)
{
  uint8_t i, *k;
  uint16_t at = OC_AT + 0x100;
  if (!v3_lfl_copy(OC_BLK, OC_AT, keys, KEYS_LEN)) return 0;
  for (i = 0, k = keys; i < OC_SLOTS; ++i, k += KEY_LEN, at += 0x100) {
    if (k[5] == strip && k[6] == height && *(uint16_t *)k == image_at &&
        k[4] == block && *(uint16_t *)(k + 2) == offset && (!mask || k[7])) {
      v3_lfl_copy(OC_BLK, at, image, (uint16_t)height * 4);
      if (mask) v3_lfl_copy(OC_BLK, at + (uint16_t)height * 4, mask, height);
      return 1;
    }
  }
  return 0;
}

void v3_objcache_put(uint8_t block, uint16_t offset, uint16_t image_at,
                     uint8_t strip, uint8_t height, const uint8_t *image,
                     const uint8_t *mask)
{
  uint8_t saved = MAP_MMU(SLOT_DATA0) & 0x3F;
  uint8_t i, *k, *slot;
  MAP_MMU(SLOT_DATA0) = OC_BLK;
  i = OC_NEXT;
  if (i >= OC_SLOTS) i = 0;
  OC_NEXT = (uint8_t)(i + 1);
  k = OC_KEYS + (uint16_t)i * KEY_LEN;
  *(uint16_t *)k = image_at;
  *(uint16_t *)(k + 2) = offset;
  k[4] = block;
  k[5] = strip;
  k[6] = height;
  k[7] = mask != 0;
  slot = OC_KEYS + 0x100 + (uint16_t)i * 0x100;
  memcpy(slot, image, (uint16_t)height * 4);
  if (mask) memcpy(slot + (uint16_t)height * 4, mask, height);
  MAP_MMU(SLOT_DATA0) = saved;
}

void v3_objcache_flush(void)
{
  uint8_t saved = MAP_MMU(SLOT_DATA0) & 0x3F;
  MAP_MMU(SLOT_DATA0) = OC_BLK;
  memset(OC_KEYS, 0, KEYS_LEN + 1);     /* (no strip is 0 lines high) */
  MAP_MMU(SLOT_DATA0) = saved;
}
