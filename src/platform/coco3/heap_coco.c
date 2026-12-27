/* SPUTM-CoCo - the inventory heap
 *
 * MEGASPUTM keeps inventory objects (each with its scripts) in a heap at
 * $8000 that is visible when the data window is unmapped (UNMAP_DS), and
 * its code unmaps the window before it reads them; an inventory script's
 * offset is its address minus HEAP ($8000). The CoCo does the same: the
 * heap is the first INV_HEAP_SIZE bytes of the near-data blocks
 * (BLK_NEAR_DATA, what map_ds_near shows at $8000).
 *
 * inv_malloc and inv_free map the near data themselves and put the caller's
 * mapping back, so they can be called with anything mapped. The pointers
 * they deal in are only good to read with the near data mapped.
 * inv_copy_in copies an object from a mapped resource into the heap through
 * a small buffer, since both live in the data window.
 *
 * Blocks carry a 2-byte size; bit 15 marks a free one (first fit, free
 * neighbours merged).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "platform.h"
#include "memmap.h"
#include "map.h"
#include "heap_coco.h"

#ifdef SCUMM_V3
#define HEAP_BASE ((uint8_t *)DATA_WINDOW_ADDR + INV_HEAP_SKIP)
#else
#define HEAP_BASE ((uint8_t *)DATA_WINDOW_ADDR)
#endif
#define HDR(at)   (*(uint16_t *)(HEAP_BASE + (at)))

static uint8_t heap_ready;

static void heap_prepare(void)
{
  if (!heap_ready) {
    HDR(0) = 0x8000 | (INV_HEAP_SIZE - 2);
    heap_ready = 1;
  }
}

void *inv_malloc(uint16_t n)
{
  uint8_t saved[MAP_DS_SAVE_SIZE];
  uint16_t at = 0;
  void *got = 0;
#ifdef GAME_LOOM
  if (n) return 0;          /* (costumes are there: memmap.h) */
#endif
  n = (n + 1) & ~1u;
  map_save_ds(saved);
  map_ds_near();
  heap_prepare();
  while (at < INV_HEAP_SIZE) {
    uint16_t hdr = HDR(at);
    uint16_t size = hdr & 0x7FFF;
    if ((hdr & 0x8000) && size >= n) {
      if (size >= n + 4) {             /* split */
        HDR(at + 2 + n) = 0x8000 | (size - n - 2);
        size = n;
      }
      HDR(at) = size;
      got = HEAP_BASE + at + 2;
      break;
    }
    at += 2 + size;
  }
  map_restore_ds(saved);
  return got;
}

void inv_free(void *p)
{
  uint8_t saved[MAP_DS_SAVE_SIZE];
  uint16_t at, hdr, next;
  if (!p) {
    return;
  }
  map_save_ds(saved);
  map_ds_near();
  heap_prepare();
  at = (uint16_t)((uint8_t *)p - HEAP_BASE) - 2;
  HDR(at) |= 0x8000;
  at = 0;
  while (at < INV_HEAP_SIZE) {
    hdr = HDR(at);
    next = at + 2 + (hdr & 0x7FFF);
    if ((hdr & 0x8000) && next < INV_HEAP_SIZE && (HDR(next) & 0x8000)) {
      HDR(at) = 0x8000 | ((hdr & 0x7FFF) + 2 + (HDR(next) & 0x7FFF));
      continue;
    }
    at = next;
  }
  map_restore_ds(saved);
}

void inv_copy_in(void *dest, const void *src, uint16_t n)
{
  uint8_t saved[MAP_DS_SAVE_SIZE];
  uint8_t buf[64];
  uint16_t done = 0;
  map_save_ds(saved);                  /* the mapping that shows src */
  while (done < n) {
    uint8_t k = n - done > sizeof buf ? (uint8_t)sizeof buf : (uint8_t)(n - done);
    uint8_t i;
    for (i = 0; i < k; ++i) {
      buf[i] = ((const uint8_t *)src)[done + i];
    }
    map_ds_near();
    for (i = 0; i < k; ++i) {
      ((uint8_t *)dest)[done + i] = buf[i];
    }
    map_restore_ds(saved);
    done += k;
  }
}
