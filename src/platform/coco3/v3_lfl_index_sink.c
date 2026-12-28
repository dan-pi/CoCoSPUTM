/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "v3_lfl_index_load.h"
#include "map.h"
#include "memmap.h"
#include "objects_v3.h"
#ifndef V3_INDEX_WRITE
#define V3_INDEX_WRITE(at,value) (((uint8_t *)0x8000)[at]=(value))
#endif
/* $38:$1700-$1eff: 2 KiB just after the packed LFL directory and before
 * gamedisk's label scratch. $3e:$0000-$0f9f: up to 1000 object records,
 * below the music driver at $1000. Caller must reserve both regions. */
uint8_t v3_lfl_index_sink(void *context,uint8_t section,uint16_t offset,
                           const uint8_t *data,uint16_t count)
{
  uint8_t saved,block;
  uint16_t limit,base,i;
  (void)context;
  if(section==V3_INDEX_OBJECTS) {block=BLK_V3_OBJECTS;base=0;limit=V3_NUM_OBJECTS*4;}
  else if(section==V3_INDEX_TABLES) {block=BLK_DISK_DIR;base=0x1700;limit=0x800;}
  else return 0;
  if(offset>limit || count>limit-offset) return 0;
  saved=MAP_MMU(SLOT_DATA0);MAP_MMU(SLOT_DATA0)=block;
  for(i=0;i<count;++i) V3_INDEX_WRITE(base+offset+i,data[i]);
  MAP_MMU(SLOT_DATA0)=saved;
  return 1;
}
