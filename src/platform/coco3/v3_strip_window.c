/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "v3_strip_window.h"
#include "map.h"
#include "v3_fullheight_map.h"
#include "v3_lfl_room.h"
#ifndef V3_WINDOW_WRITE
#define V3_WINDOW_WRITE(at, value) (((uint8_t *)0x8000)[at] = (value))
#endif
#define V3_ROOM_BITMAP V3_FH_BITMAP_FIRST
#define V3_ROOM_MASK V3_FH_ROOM_MASK_FIRST
#define V3_WINDOW_STRIPS V3_FH_WINDOW_STRIPS

void fastcopy(void *dst, const void *src, uint16_t n);   /* comp_rows.asm */
void fastzero(void *dst, uint16_t n);

uint8_t v3_strip_window_store(uint8_t slot, uint8_t height,
                              const uint8_t *image, const uint8_t *mask)
{
  uint8_t saved, block, rest;
  uint16_t at, n, seg, c;
  if (slot >= V3_WINDOW_STRIPS || !height || height > 200) return 0;
  saved=MAP_MMU(SLOT_DATA0) & 0x3F;
  block=V3_ROOM_BITMAP+(slot >> 4);
  MAP_MMU(SLOT_DATA0)=block;
  at=(uint16_t)(slot & 15)*512;         /* rows 0-127: 4 bytes a row, then 0 past the height */
  n=(uint16_t)(height<128 ? height : 128)*4;
  fastcopy((uint8_t *)0x8000+at,image,n);
  image+=n;
  fastzero((uint8_t *)0x8000+at+n,512-n);
  block=V3_ROOM_BITMAP+3+(slot>=28);
  MAP_MMU(SLOT_DATA0)=block;
  at=(uint16_t)(slot>=28 ? slot-28 : slot)*288;
  n=0;                                  /* rows 128-199 */
  if (height>128) {
    n=(uint16_t)(height-128)*4;
#ifdef V4_PLANE2
    if (v4_two_planes) n=288;           /* (and what is below the picture) */
#endif
    fastcopy((uint8_t *)0x8000+at,image,n);
  }
  fastzero((uint8_t *)0x8000+at+n,288-n);
  at=(uint16_t)slot*200;
  block=V3_ROOM_MASK+(uint8_t)(at >> 13);
  at &= 0x1fff;
  MAP_MMU(SLOT_DATA0)=block;
  c=height;                             /* the mask: height bytes, then 0, to 200 (a block may end) */
  rest=200;
  while (rest) {
    seg=0x2000-at;
    if (seg>rest) seg=rest;
    n=c<seg ? c : seg;
    if (n) fastcopy((uint8_t *)0x8000+at,mask,n);
    mask+=n;
    c-=n;
    if (seg>n) fastzero((uint8_t *)0x8000+at+n,seg-n);
    at+=seg;
    rest-=(uint8_t)seg;
    if (at == 0x2000) { at=0; MAP_MMU(SLOT_DATA0)=++block; }
  }
  MAP_MMU(SLOT_DATA0)=saved;
  return 1;
}
