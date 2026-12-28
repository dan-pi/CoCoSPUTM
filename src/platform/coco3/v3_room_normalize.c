/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "v3_room_normalize.h"
#include "v3_lfl_banked.h"
#include "map.h"
#ifndef V3_NORMAL_READ
#define V3_NORMAL_READ(at) (((uint8_t *)0x8000)[at])
#endif
#ifndef V3_NORMAL_WRITE
#define V3_NORMAL_WRITE(at,value) (((uint8_t *)0x8000)[at]=(value))
#endif
static uint16_t le(const uint8_t *p) { return (uint16_t)p[0]|((uint16_t)p[1]<<8); }
static void swap_word(uint8_t block,uint16_t offset,uint16_t at)
{
  uint32_t position=(uint32_t)offset+at;
  uint8_t first,second;
  uint16_t pos=(uint16_t)(position & 0x1fff);
  block+=(uint8_t)(position >> 13);
  MAP_MMU(SLOT_DATA0)=block; first=V3_NORMAL_READ(pos);
  if(pos==0x1fff) {MAP_MMU(SLOT_DATA0)=block+1;second=V3_NORMAL_READ(0);V3_NORMAL_WRITE(0,first);MAP_MMU(SLOT_DATA0)=block;V3_NORMAL_WRITE(pos,second);}
  else {second=V3_NORMAL_READ(pos+1);V3_NORMAL_WRITE(pos,second);V3_NORMAL_WRITE(pos+1,first);}
}
uint8_t v3_room_normalize(uint8_t block,uint16_t offset,uint16_t length)
{
  uint8_t h[29],saved,i,n;
  uint16_t image,table_end;
  if(length<29 || offset>=0x2000 || (uint32_t)block+(((uint32_t)offset+length-1)>>13)>=0x40) return 0;
  if(!v3_lfl_copy(block,offset,h,sizeof h)) return 0;
  n=h[20]; table_end=29+(uint16_t)n*4; image=le(h+10);
  if(le(h)!=length || table_end>length || image<table_end || image>=length ||
     !le(h+4) || (le(h+4)&7) || !le(h+6) || le(h+6)>200) return 0;
  saved=MAP_MMU(SLOT_DATA0);
  swap_word(block,offset,0);swap_word(block,offset,4);swap_word(block,offset,6);
  swap_word(block,offset,10);swap_word(block,offset,21);swap_word(block,offset,25);swap_word(block,offset,27);
  for(i=0;i<n;++i)swap_word(block,offset,29+(uint16_t)i*2);
  MAP_MMU(SLOT_DATA0)=saved;
  return 1;
}
