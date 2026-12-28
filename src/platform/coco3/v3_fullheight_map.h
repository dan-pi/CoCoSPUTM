/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SPUTM_V3_FULLHEIGHT_MAP_H
#define SPUTM_V3_FULLHEIGHT_MAP_H
/* Proposed physical layout for v3 full-height renderer. These reservations
 * must be enabled together with SCUMM_V3_FULLHEIGHT cache allocation; this
 * header alone does not change the live renderer. */
#define V3_FH_COMPOSITE_FIRST 0x0e
#define V3_FH_COMPOSITE_BLOCKS 5
#define V3_FH_BITMAP_FIRST 0x13
#define V3_FH_BITMAP_BLOCKS 5
#define V3_FH_ROOM_MASK_FIRST 0x2a
#define V3_FH_ROOM_MASK_BLOCKS 2
#define V3_FH_VIEW_MASK 0x2c
#define V3_FH_ACTOR_FIRST 0x2d
#define V3_FH_ACTOR_BLOCKS 2
/* One private 8 KiB block, temporarily mapped at $c000 while decoding. */
#define V3_FH_WORKSPACE 0x37
#define V3_FH_SCRATCH_BYTES 4096u
#define V3_FH_IMAGE_OFFSET 4096u
#define V3_FH_MASK_OFFSET 4896u
#define V3_FH_WINDOW_STRIPS 48
#define V3_FH_VIEW_STRIPS 40
#define V3_FH_ROWS 200
#if V3_FH_COMPOSITE_FIRST + V3_FH_COMPOSITE_BLOCKS != V3_FH_BITMAP_FIRST
#error invalid v3 composite/bitmap blocks
#endif
#if V3_FH_BITMAP_FIRST + V3_FH_BITMAP_BLOCKS != 0x18
#error v3 bitmap overlaps engine code banks
#endif
#if V3_FH_ROOM_MASK_FIRST + V3_FH_ROOM_MASK_BLOCKS != V3_FH_VIEW_MASK
#error v3 room mask overlaps view mask
#endif
#if V3_FH_VIEW_MASK + 1 != V3_FH_ACTOR_FIRST
#error v3 view mask overlaps actor buffers
#endif
#if V3_FH_ACTOR_FIRST + V3_FH_ACTOR_BLOCKS != 0x2f
#error v3 actor buffers overlap sound
#endif
#endif
