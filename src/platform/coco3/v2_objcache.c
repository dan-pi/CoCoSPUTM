/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Zak and MM: unpacked object images, kept while the room is loaded.
 * Scripts swap the same few scenery poses over and over, and unpacking one
 * costs about ten times what copying it does. They live in screen B's tail
 * (block SCREEN_B + SCREEN_BLOCKS - 1 from $0800), which the disk cache
 * leaves alone (diskio_coco.c).
 */
#include <string.h>
#include "memmap.h"
#include "map.h"
#include "room.h"
#include "v2_objcache.h"

#define OC_BLK     (BLK_SCREEN_B + SCREEN_BLOCKS - 1)
#define SLOTS      16
#define SLOT_BYTES 256
#define CELLS      8           /* the largest image kept: w * h cells */
#define RING       48          /* the composite's ring of strips (gfx_coco.c) */

static uint16_t k_src[SLOTS], k_end[SLOTS];
static uint8_t  k_w[SLOTS], k_h[SLOTS];   /* 8-pixel cells; w 0 = empty */
static uint8_t  next_slot;

/* Slot i to or from w composite strips of the ring from `strip`. A strip is
 * 4 bytes a row, so h cells of one are h * 32 bytes together. */
static void move(uint8_t i, uint8_t strip, uint8_t row, uint8_t w, uint8_t h,
                 uint8_t to_comp)
{
  uint8_t saved0 = MAP_MMU(SLOT_DATA0) & 0x3F, saved1 = MAP_MMU(SLOT_DATA1) & 0x3F;
  uint8_t *kept = (uint8_t *)(0x8800u + (uint16_t)i * SLOT_BYTES);
  uint16_t n = (uint16_t)h * 32;
  MAP_MMU(SLOT_DATA0) = OC_BLK;
  for (; w; --w, ++strip, kept += n) {
    uint8_t *at;
    if (strip >= RING) strip -= RING;
    MAP_MMU(SLOT_DATA1) = (uint8_t)(BLK_OBJECT_CACHE + (strip >> 4));
    at = (uint8_t *)(0xA000u + (uint16_t)(strip & 15) * 512 + (uint16_t)row * 4);
    if (to_comp) memcpy(at, kept, n);
    else memcpy(kept, at, n);
  }
  MAP_MMU(SLOT_DATA0) = saved0;
  MAP_MMU(SLOT_DATA1) = saved1;
}

#define VIEW       40          /* strips and rows of the play area */
#define ROWS       128

extern uint8_t comp_rot;       /* actor_asm.asm: view strip 0's place */
extern uint8_t room_ring, room_rot;   /* room_asm.asm */

/* Only a small image wholly on show is kept. */
static uint8_t keeps(int8_t screen_x, uint8_t y, uint8_t w, uint8_t h)
{
  return screen_x >= 0 && screen_x + w <= VIEW && y + h <= ROWS / 8 &&
         (uint16_t)w * h <= CELLS;
}

static uint8_t strip_of(int8_t screen_x)
{
  uint8_t strip = (uint8_t)(comp_rot + screen_x);
  return strip >= RING ? (uint8_t)(strip - RING) : strip;
}

static uint16_t get(uint16_t src, int8_t screen_x, uint8_t y, uint8_t w, uint8_t h)
{
  uint8_t i;
  if (!keeps(screen_x, y, w, h)) return 0;
  for (i = 0; i < SLOTS; ++i) {
    if (k_src[i] == src && k_w[i] == w && k_h[i] == h) {
      move(i, strip_of(screen_x), (uint8_t)(y * 8), w, h, 1);
      return k_end[i];
    }
  }
  return 0;
}

static void put(uint16_t src, uint16_t end, int8_t screen_x, uint8_t y,
                     uint8_t w, uint8_t h)
{
  uint8_t i = next_slot;
  if (!keeps(screen_x, y, w, h)) return;
  next_slot = (uint8_t)(i + 1 == SLOTS ? 0 : i + 1);
  k_src[i] = src;
  k_end[i] = end;
  k_w[i] = w;
  k_h[i] = h;
  move(i, strip_of(screen_x), (uint8_t)(y * 8), w, h, 0);
}

uint16_t v2_comp_object(uint16_t src, int8_t screen_x, uint8_t y, uint8_t w, uint8_t h)
{
  uint16_t end = get(src, screen_x, y, w, h);
  if (end) return end;
  room_block = BLK_OBJECT_CACHE;
  room_strips = VIEW;
  room_ring = RING;
  room_rot = comp_rot;
  end = room_decode((uint8_t)(BLK_HEAP_FIRST + (src >> 13)), src & 0x1FFF, screen_x,
                    (uint8_t)(y * 8), (uint16_t)w * 8, (uint8_t)(h * 8));
  room_ring = 0;
  room_block = BLK_ROOM_BITMAP;
  room_strips = ROOM_MAX_STRIPS;
  put(src, end, screen_x, y, w, h);
  return end;
}

void v2_objcache_flush(void)
{
  memset(k_w, 0, sizeof k_w);
}
