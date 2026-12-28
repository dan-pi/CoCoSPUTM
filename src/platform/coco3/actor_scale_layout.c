/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* ScummVM-style scale geometry; v3 bank 6, no MMU borrowing. */
#include "actor_scale.h"

extern const uint8_t actor_scale_table[256];     /* actor_scale.c */

uint16_t actor_scale_count(uint8_t phase, int8_t step, uint16_t n, uint8_t scale)
{
#ifdef _CMOC_VERSION_
  uint8_t hi = 0, lo = 0;
  /* in C, a call and a table lookup for every pixel counted: 7% of a walk */
  if (scale == 255) return n;
  if (!n) return 0;
  asm {
        pshs    y
        ldx     #_actor_scale_table+128 ; B indexes it as -128..127
        ldb     phase
        eorb    #$80
        ldy     n
@loop   lda     b,x
        cmpa    scale
        bhs     @skip
        inc     lo
        bne     @skip
        inc     hi
@skip   addb    step
        leay    -1,y
        bne     @loop
        puls    y
  }
  return (uint16_t)(((uint16_t)hi << 8) | lo);
#else
  uint16_t out = 0;
  while (n--) {
    out += scale == 255 || actor_scale_table[phase] < scale;
    phase += step;
  }
  return out;
#endif
}

void actor_scale_layout(int16_t x, int16_t y, uint16_t width, uint16_t height,
    uint8_t mirror, uint8_t sx, uint8_t sy, actor_scale_layout_t *out)
{
  uint16_t ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
  int16_t dx, dy;
  int8_t step = mirror ? -1 : 1;
  out->phase_x = (uint8_t)(mirror ? 128 + ax : 128 - ax);
  out->phase_y = (uint8_t)(128 - ay);
  dx = (int16_t)actor_scale_count(out->phase_x, step, ax, sx);
  dy = (int16_t)actor_scale_count(out->phase_y, 1, ay, sy);
  out->width = actor_scale_count(out->phase_x, step, width, sx);
  out->height = actor_scale_count(out->phase_y, 1, height, sy);
  out->x = mirror ? (x < 0 ? dx : -dx) - (int16_t)out->width : (x < 0 ? -dx : dx);
  out->y = y < 0 ? -dy : dy;
}
