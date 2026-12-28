/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* The composed background, back over a rectangle of a screen. The composite
 * keeps it in 48 strips 8 pixels wide, a ring: rows 0-127 of 16 strips to a
 * block (512 bytes a strip), rows 128-199 of 28 and 20 (288 bytes). Neighbours
 * in a block are copied together, in one call (comp_cols: comp_rows.asm). */

#include "memmap.h"
#include "map.h"
#include "v3_fullheight_map.h"
#include "v3_fullheight_renderer.h"

/* cols columns of n rows of 4 bytes: src is an offset in the $8000 window, dst
 * in the $A000 one; the next column is `step` further in the first */
void comp_cols(uint16_t src, uint16_t dst, uint8_t n, uint8_t cols, uint16_t step);

uint8_t v3_renderer_restore(v3_fullheight_renderer *r, uint8_t first_column,
                            uint8_t columns, uint8_t source_y, uint8_t screen_y,
                            uint8_t rows, uint8_t screen_block, uint8_t xoff)
{
  uint8_t save4, save5, save, first, s, c, k, i, n, sy, dy;
  uint16_t byte_x, src, dst, step, at;
  byte_x=(uint16_t)xoff+(uint16_t)first_column*4;
  if (!r->ready || (uint16_t)first_column+columns>40 ||
      byte_x+(uint16_t)columns*4>256) return 0;    /* (the rows are clipped to the room: gfx_coco.c) */
  first=(uint8_t)((r->composed_left+first_column)%48u);
  save4=MAP_MMU(SLOT_DATA0) & 0x3F; save5=MAP_MMU(SLOT_DATA1) & 0x3F;
  /* in runs of rows that stay in one composite block and one screen block */
  for (i=0;i<rows;i+=n) {
    sy=source_y+i; dy=screen_y+i;
    n=(uint8_t)(sy<128 ? 128 : 200)-sy;
    k=32-(dy & 31);
    if (n>k) n=k;
    k=rows-i;
    if (n>k) n=k;
    MAP_MMU(SLOT_DATA1)=screen_block+(dy >> 5);
    dst=((uint16_t)(dy & 31) << 8)+byte_x;
    at=(uint16_t)(uint8_t)(sy & 127) << 2;
    for (s=first,c=columns;c;c-=k) {
      if (sy<128) {
        save=s >> 4;
        step=512;
        k=16-(s & 15);
        src=(uint16_t)(uint8_t)(16-k) << 9;
      }
      else {
        save=3;
        step=288;
        k=28-s;
        if (s>=28) {
          save=4;
          k=48-s;
        }
        src=(uint16_t)(uint8_t)((save==3 ? 28 : 20)-k)*288;
      }
      MAP_MMU(SLOT_DATA0)=V3_FH_COMPOSITE_FIRST+save;
      if (k>c) k=c;
      comp_cols(src+at,dst,n,k,step);
      dst+=(uint16_t)k << 2;
      s+=k;
      if (s==48) s=0;
    }
  }
  MAP_MMU(SLOT_DATA0)=save4; MAP_MMU(SLOT_DATA1)=save5;
  return 1;
}
