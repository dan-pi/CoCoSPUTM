/* CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "v3_native_strip.h"

uint8_t v3_native_image_begin(v3_image_job *j, const uint8_t *src,
                              uint16_t len, uint8_t height, uint8_t *out)
{
  if (!height || height > 200) return 0;
  j->src=src; j->out=out; j->len=len; j->pos=0;
  j->remaining=(uint16_t)height*8; j->height=height;
  j->x=0; j->y=0; j->count=0; j->pair=0; j->phase=0;
  j->mode=0; j->color=0;
  return 1;
}
