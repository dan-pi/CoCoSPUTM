/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "v3_fullheight_renderer.h"
#include "v3_fullheight_map.h"
#include "map.h"
#ifdef OBJ_CACHE
#include "v3_objcache.h"
#endif

uint8_t v3_renderer_room(v3_fullheight_renderer *r, uint8_t block,
                         uint16_t offset, uint16_t len, uint16_t strips)
{
#ifdef OBJ_CACHE
  v3_objcache_flush();          /* (a new room, perhaps at the same place) */
#endif
  return v3_renderer_init(r,block,offset,len,strips,(uint8_t *)0xc000,
                          V3_FH_SCRATCH_BYTES,
                          (uint8_t *)(0xc000u+V3_FH_IMAGE_OFFSET),
                          (uint8_t *)(0xc000u+V3_FH_MASK_OFFSET));
}

uint8_t v3_renderer_workspace_step(v3_fullheight_renderer *r, uint16_t budget)
{
  uint8_t saved=MAP_MMU(SLOT_DATA2) & 0x3F, result;
  MAP_MMU(SLOT_DATA2)=V3_FH_WORKSPACE;
  result=v3_renderer_step(r,budget);
  MAP_MMU(SLOT_DATA2)=saved;
  return result;
}

uint8_t v3_renderer_workspace_object(v3_fullheight_renderer *r, uint16_t image_at,
                                     uint16_t room_strip, int16_t y, uint16_t width,
                                     uint8_t height, uint8_t transparent,
                                     uint8_t has_mask, uint8_t combine_or)
{
  uint8_t saved=MAP_MMU(SLOT_DATA2) & 0x3F, result;
  MAP_MMU(SLOT_DATA2)=V3_FH_WORKSPACE;
  result=v3_renderer_object(r,image_at,room_strip,y,width,height,transparent,
                            has_mask,combine_or);
  MAP_MMU(SLOT_DATA2)=saved;
  return result;
}
