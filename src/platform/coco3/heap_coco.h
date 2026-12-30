/* CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* the inventory heap (heap_coco.c)
 */

#ifndef SPUTM_HEAP_COCO_H
#define SPUTM_HEAP_COCO_H

#include "stdint.h"

/* 16K at $8000 with the near data mapped: 80 inventory objects of the
 * 90th-percentile size (165 bytes in Zak) need about 13K. */
#ifdef GAME_LOOM                       /* ($36 has the fonts: memmap.h) */
#define INV_HEAP_SKIP 0u
#define INV_HEAP_SIZE 0x2000u
#else
#if defined(GAME_MONKEY) && !defined(GAME_PASS)
/* (all 8K: its longest tune is 33K, and its hero carries 6.6K by the end of
 * part three) */
#define INV_HEAP_SKIP 0u
#elif defined(SCUMM_V3)
/* (v3: the first 1.5K of it is the tail of a 7th-block-sized sound,
 * sound_coco.c: Loom's biggest MT-32 track is 50,559 bytes) */
#define INV_HEAP_SKIP 0x600u
#else
#define INV_HEAP_SKIP 0u
#endif
#ifdef SCUMM_V3
#ifdef GAME_MONKEY
#ifdef GAME_PASS
#define INV_HEAP_SIZE (0x2000u - INV_HEAP_SKIP)   /* (then code bank 5: memmap.h) */
#else
#define INV_HEAP_SIZE (0x2000u - V4_NAMES_SIZE)   /* (top 960B: V4_NAMES_AT) */
#endif
#else
#define INV_HEAP_SIZE (0x4000u - INV_HEAP_SKIP)
#endif
#else
#define INV_HEAP_SIZE 0x4000u
#endif
#endif

void *inv_malloc(uint16_t n);
void inv_free(void *p);
void inv_copy_in(void *dest, const void *src, uint16_t n);

#endif
