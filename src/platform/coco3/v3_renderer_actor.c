/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "memmap.h"
#include "v3_fullheight_renderer.h"
#include "v3_actor_mask.h"
#include "actorgfx.h"

uint8_t v3_renderer_actor(v3_fullheight_renderer *r, uint16_t canvas,
                          uint8_t width, uint8_t height, int16_t sx, int16_t sy,
                          uint8_t masking, uint8_t screen_block,
                          uint8_t screen_top, uint8_t viewport_rows)
{
  if (!r->ready || !width || !height ||
      (screen_block!=0 && screen_block!=7) ||
      (uint16_t)screen_top+viewport_rows>200 ||
      (uint32_t)canvas+(uint16_t)width*height>0x4000UL) return 0;
  if (masking && !v3_actor_mask(canvas,width,height,sx,sy)) return 0;
  actor_put_fullheight(canvas,width,height,sx,sy,screen_block,
                       screen_top,viewport_rows);
  return 1;
}
