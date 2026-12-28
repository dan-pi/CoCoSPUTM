/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "memmap.h"
#include "v3_strip_composite.h"
#include "map.h"
#include "v3_fullheight_map.h"
#ifndef V3_COMP_READ
#define V3_COMP_READ(at) (((const uint8_t *)0x8000)[at])
#endif
#ifndef V3_COMP_WRITE
#define V3_COMP_WRITE(at,value) (((uint8_t *)0xa000)[at]=(value))
#endif
#define V3_COMPOSITE V3_FH_COMPOSITE_FIRST
#define V3_BITMAP V3_FH_BITMAP_FIRST
#define V3_MASK V3_FH_ROOM_MASK_FIRST
#define V3_VIEW_MASK V3_FH_VIEW_MASK

/* comp_rows.asm: n rows of 4 bytes, src in the $8000 window, dst in the $A000 one */
void comp_rows(uint16_t src, uint16_t dst, uint8_t n);
void fastcopy(void *dst, const void *src, uint16_t n);

static uint16_t upper(uint8_t strip) { return (uint16_t)(strip & 15)*512; }
static uint16_t lower(uint8_t strip) { return (uint16_t)(strip >= 28 ? strip-28 : strip)*288; }

/* Rows y0..y1-1 of the strip. */
uint8_t v3_composite_copy_strip(uint8_t room_slot, uint8_t composite_slot,
                                uint8_t y0, uint8_t y1)
{
  uint8_t save4,save5;
  uint16_t at,n;
  if (room_slot>=48 || composite_slot>=48 || y1>200) return 0;
  save4=MAP_MMU(SLOT_DATA0) & 0x3F; save5=MAP_MMU(SLOT_DATA1) & 0x3F;
  if (y0<128) {
    at=(uint16_t)y0*4;
    n=(uint16_t)(y1<128 ? y1 : 128)*4-at;
    MAP_MMU(SLOT_DATA0)=V3_BITMAP+(room_slot >> 4);
    MAP_MMU(SLOT_DATA1)=V3_COMPOSITE+(composite_slot >> 4);
    fastcopy((uint8_t *)0xa000+upper(composite_slot)+at,(const uint8_t *)0x8000+upper(room_slot)+at,n);
  }
  if (y1>128) {
    at=(uint16_t)(y0>128 ? y0-128 : 0)*4;
    n=(uint16_t)(y1-128)*4-at;
    MAP_MMU(SLOT_DATA0)=V3_BITMAP+3+(room_slot>=28);
    MAP_MMU(SLOT_DATA1)=V3_COMPOSITE+3+(composite_slot>=28);
    fastcopy((uint8_t *)0xa000+lower(composite_slot)+at,(const uint8_t *)0x8000+lower(room_slot)+at,n);
  }
  MAP_MMU(SLOT_DATA0)=save4; MAP_MMU(SLOT_DATA1)=save5;
  return 1;
}

uint8_t v3_view_mask_copy_strip(uint8_t room_slot, uint8_t column)
{
  uint8_t save4,save5,block;
  uint16_t src,dst,n;
  if (room_slot>=48 || column>=40) return 0;
  save4=MAP_MMU(SLOT_DATA0) & 0x3F; save5=MAP_MMU(SLOT_DATA1) & 0x3F;
  MAP_MMU(SLOT_DATA1)=V3_VIEW_MASK;
  src=(uint16_t)room_slot*200;
  dst=(uint16_t)column*200;
  block=V3_MASK+(uint8_t)(src >> 13);
  src &= 0x1fff;
  MAP_MMU(SLOT_DATA0)=block;
  n=0x2000-src;                         /* (the strip may run on into the next block) */
  if (n>200) n=200;
  fastcopy((uint8_t *)0xa000+dst,(const uint8_t *)0x8000+src,n);
  if (n<200) {
    MAP_MMU(SLOT_DATA0)=block+1;
    fastcopy((uint8_t *)0xa000+dst+n,(const uint8_t *)0x8000,200-n);
  }
  MAP_MMU(SLOT_DATA0)=save4; MAP_MMU(SLOT_DATA1)=save5;
  return 1;
}

uint8_t v3_composite_restore(uint8_t composite_slot, uint8_t view_column,
                             uint8_t source_y, uint8_t screen_y, uint8_t rows,
                             uint8_t screen_block, uint8_t xoff)
{
  uint8_t save4,save5,i,n,k,sy,dy;
  uint16_t src,byte_x;
  byte_x=(uint16_t)xoff+(uint16_t)view_column*4;
  if (composite_slot>=48 || view_column>=40 ||
      (screen_block!=0 && screen_block!=7) || byte_x+4>256 ||
      (uint16_t)source_y+rows>200 || (uint16_t)screen_y+rows>200) return 0;
  if (!rows) return 1;
  save4=MAP_MMU(SLOT_DATA0) & 0x3F; save5=MAP_MMU(SLOT_DATA1) & 0x3F;
  /* in runs of rows that stay in one composite block and one screen block */
  for(i=0;i<rows;i+=n) {
    sy=source_y+i; dy=screen_y+i;
    if (sy<128) {
      MAP_MMU(SLOT_DATA0)=V3_COMPOSITE+(composite_slot >> 4);
      src=upper(composite_slot)+(uint16_t)sy*4;
      n=128-sy;
    } else {
      MAP_MMU(SLOT_DATA0)=V3_COMPOSITE+3+(composite_slot>=28);
      src=lower(composite_slot)+(uint16_t)(sy-128)*4;
      n=200-sy;
    }
    k=32-(dy & 31);
    if (n>k) n=k;
    k=rows-i;
    if (n>k) n=k;
    MAP_MMU(SLOT_DATA1)=screen_block+(dy >> 5);
    comp_rows(src,(uint16_t)(dy & 31)*256+byte_x,n);
  }
  MAP_MMU(SLOT_DATA0)=save4; MAP_MMU(SLOT_DATA1)=save5;
  return 1;
}
