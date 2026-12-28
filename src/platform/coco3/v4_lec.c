/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Monkey Island's files (v4_lec_core.h) from the CoCo's disks.  The disks hold
 * them unchanged: 000.LFL as file 0, DISKnn.LEC as file nn (v3_lfl_disk.c
 * unscrambles the .LEC bytes).  The index tables are in the unused part of
 * block $38, past the few directory entries Monkey Island has. */
#include <stdint.h>
#include "v4_lec.h"
#include "v3_lfl_disk.h"
#include "map.h"
#include "memmap.h"
#include "objects_v3.h"

void fastcopy(void *dst, const void *src, uint16_t n);   /* comp_rows.asm */
extern v3_lfl_disk native_lfl_disk;

#define V4_TABLES_AT 0x1100u        /* to $1c53 of block $38 */

/* `n` bytes to or from `at` in a block (not across its end) */
static void block_move(uint8_t block, uint16_t at, uint8_t *near_data, uint16_t n, uint8_t out)
{
  uint8_t saved = MAP_MMU(SLOT_DATA0) & 0x3F;
  MAP_MMU(SLOT_DATA0) = block;
  if (out) fastcopy((uint8_t *)0x8000 + at, near_data, n);
  else fastcopy(near_data, (const uint8_t *)0x8000 + at, n);
  MAP_MMU(SLOT_DATA0) = saved;
}

static uint16_t out_start;          /* where the load goes, from the start of */
static uint8_t out_block;           /*  this block */

static void heap_put(uint16_t to, uint8_t *src, uint16_t n)
{
  uint16_t dest = out_start + to;
  while (n) {
    uint16_t k = 0x2000u - (dest & 0x1fff);
    if (k > n) k = n;
    block_move(out_block + (uint8_t)(dest >> 13), dest & 0x1fff, src, k, 1);
    dest += k; src += k; n -= k;
  }
}

static uint8_t heap_copy(uint8_t file, uint32_t at, uint16_t to, uint16_t n)
{
  uint8_t block = (uint8_t)(out_block + (uint8_t)(to >> 13));
  to = (to & 0x1fff) + out_start;              /* (both under 8K) */
  if (to >= 0x2000u) { to -= 0x2000u; ++block; }
  return v3_lfl_disk_copy(&native_lfl_disk, file, at, block, to, n);
}

#define V4_READ(file, at, dst, n) v3_lfl_disk_read(&native_lfl_disk, file, at, dst, n)
#define V4_TAB_GET(at, dst, n) block_move(BLK_DISK_DIR, V4_TABLES_AT + (at), dst, n, 0)
#define V4_TAB_PUT(at, src, n) block_move(BLK_DISK_DIR, V4_TABLES_AT + (at), src, n, 1)
#define V4_OBJ_PUT(at, src, n) block_move(BLK_V3_OBJECTS, at, src, n, 1)
#define V4_OUT(at, src, n) heap_put(at, src, n)
#define V4_COPY(file, at, to, n) heap_copy(file, at, to, n)
#include "v4_lec_core.h"

uint8_t v4_lec_index(void) { return v4_index_load(); }

uint16_t v4_lec_find(uint8_t kind, uint8_t id)
{
  if (kind == V4_ROOM) v3_lfl_disk_more(1);    /* (until v4_lec_load) */
  return v4_find(kind, id);
}

/* `page`: in the heap, or past it in the costumes' area */
uint16_t v4_lec_load(uint16_t page)
{
  uint8_t ok;
  out_block = (uint8_t)(BLK_HEAP_FIRST + (page >> 5));
  out_start = (page & 31) << 8;
  if (page < 256 && (uint32_t)page * 256 + v4_found.length > 0x10000UL) return 0;
  ok = v4_copy();
  v3_lfl_disk_more(0);
  if (!ok) return 0;
  return v4_found.length;
}

/* `max`: see diskio_native_sound */
uint16_t v4_lec_sound(uint8_t id, uint8_t block, uint8_t max)
{
  uint16_t limit = (uint16_t)max << 13;
  uint8_t kind;
  char tag = 'A';
  out_start = 0;
  if (max & V4_ADLIB) {
    if (!v4_find_track(id, tag, 0x7fff)) return 0;
    if (max == V4_ADLIB) {
      if (!V4_READ(v4_found.file, v4_found.at + 8, &kind, 1)) return 0;
      if (kind == 0x80) return v4_found.length | V4_ADLIB_MUSIC;
      if (v4_found.length > SFX_LOAD_MAX) return 0;
      block = BLK_MUSIC_DRV;
      out_start = SFX_LOAD_AT;
    }
  }
  else {
    if (!limit) {                        /* past a long tune (SOUND_TAIL) */
      out_start = SOUND_TAIL;
      limit = 0x2000u - SOUND_TAIL;
    }
    tag = 'W';
    if (!v4_find_track(id, tag, limit)) return 0;
  }
  out_block = block;
  if (!v4_copy()) return 0;
  return v4_found.length;
}
