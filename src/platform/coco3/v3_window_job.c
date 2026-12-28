/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "v3_window_job.h"
#include "v3_strip_window.h"
uint8_t v3_window_begin(v3_window_job *j, uint8_t block, uint16_t offset,
                        uint16_t len, uint16_t strip, uint8_t slot,
                        uint8_t *scratch, uint16_t capacity,
                        uint8_t *image, uint8_t *mask)
{
  j->state=0;
  if (slot>=48) return 0;
  if (!v3_lfl_strip_begin(&j->strip,block,offset,len,strip,scratch,capacity,image,mask)) return 0;
  j->slot=slot; j->state=1;
  return 1;
}
uint8_t v3_window_step(v3_window_job *j, uint16_t budget)
{
  uint8_t result;
  if (j->state!=1) return j->state;     /* (2 done, 0 failed) */
  result=v3_lfl_strip_step(&j->strip,budget);
  if (!result) {j->state=0; return 0;}
  if (result==1) return 1;
  if (!v3_strip_window_store(j->slot,j->strip.height,j->strip.image,j->strip.mask)) {
    j->state=0; return 0;
  }
  j->state=2;
  return 2;
}
