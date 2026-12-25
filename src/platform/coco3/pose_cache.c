/* SPUTM-CoCo - composed character frames kept in RAM past 512K
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

/* A walking character repeats a few frames: keep each canvas (before the
 * scenery mask) and copy it back instead of unpacking its cels again. Only
 * with RAM past 512K (diskio_coco.c leaves us its top 16 blocks); without
 * it nothing changes. */
#include <string.h>
#include "stdint.h"
#include "pose_cache.h"

#define POSES      32          /* two to a block */
#define POSE_BYTES 0x1000u

extern uint8_t x_blocks;       /* diskio_coco.c: blocks found past 512K */
void pose_copy(uint16_t canvas_off, uint16_t off, uint8_t block, uint16_t len, uint8_t store);

static struct pose_key keys[POSES];
static uint8_t next;

void pose_flush(void)
{
  memset(keys, 0, sizeof keys);        /* (w = 0: free) */
}

/* 1: the canvas is filled from the cache. 0: draw it, then pose_keep. */
uint8_t pose_fetch(const struct pose_key *k, uint16_t canvas_off)
{
  uint8_t i;
  uint16_t len = (uint16_t)k->w * k->h;
  if (!x_blocks || len > POSE_BYTES) return 0;
  for (i = 0; i < POSES; ++i) {
    if (memcmp(&keys[i], k, sizeof *k) == 0) {
      pose_copy(canvas_off, (i & 1) ? POSE_BYTES : 0u,
                (uint8_t)(0x40 + x_blocks - POSES / 2 + (i >> 1)), len, 0);
      return 1;
    }
  }
  return 0;
}

void pose_keep(const struct pose_key *k, uint16_t canvas_off)
{
  uint16_t len = (uint16_t)k->w * k->h;
  if (!x_blocks || len > POSE_BYTES) return;
  memcpy(&keys[next], k, sizeof *k);
  pose_copy(canvas_off, (next & 1) ? POSE_BYTES : 0u,
            (uint8_t)(0x40 + x_blocks - POSES / 2 + (next >> 1)), len, 1);
  next = (uint8_t)((next + 1) & (POSES - 1));
}
