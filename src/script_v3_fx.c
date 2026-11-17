/* SPUTM-CoCo - v3 room-change effects (oldRoomEffect), after ScummVM's
 * transitionEffect and dissolveEffect: effects 1-4 are box and iris wipes over
 * 8x8 blocks, 128 a dissolve of 8x4 blocks; the rest (129...) are a cut.
 * The new picture comes in (comp_restore) or the old one goes out to black.
 * Kept in bank 5, which has the room (bank 3's gfx_coco.c has not).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <stdint.h>
#include "platform.h"
#include "actorgfx.h"

static uint8_t fx_top, fx_rows;

/* ScummVM's transitionEffect 0-3 (effects 1-4): per iteration four moving
 * rectangles of 8x8 blocks (left, top, right, bottom; a row when top equals
 * bottom, else a column), each with its step. 24 stands for the last row,
 * 127 (ScummVM's 255) for a rectangle not used. */
static const uint8_t tr_iter[4] = { 13, 25, 25, 25 };
static const int8_t tr_step[4][16] = {
  {  1, 1, -1, 1,  -1, 1, -1, -1,  1, -1, -1, -1,  1, 1, 1, -1 },
  {  0, 1,  2, 1,   2, 0,  2,  1,  2,  0,  2,  1,  0, 0, 0, 0 },
  { -2,-1,  0,-1,  -2,-1, -2,  0, -2, -1, -2,  0,  0, 0, 0, 0 },
  {  0,-1, -2,-1,  -2, 0, -2, -1, -2,  0, -2, -1,  0, 0, 0, 0 }
};
static const int8_t tr_start[4][16] = {
  {  0, 0, 39, 0,  39, 0, 39, 24,  0, 24, 39, 24,  0, 0, 0, 24 },
  {  0, 0,  0, 0,   0, 0,  0,  0,  1,  0,  1,  0, 127, 0, 0, 0 },
  { 39,24, 39,24,  39,24, 39, 24, 38, 24, 38, 24, 127, 0, 0, 0 },
  {  0,24, 39,24,  39, 0, 39, 24, 38,  0, 38, 24, 127, 0, 0, 0 }
};

/* a rectangle of the picture (8-pixel columns, pixel rows): the new
 * picture's, coming in, or black, going out */
static void fx_region(uint8_t in, uint8_t dst, uint8_t c, uint8_t w, uint8_t y, uint8_t h)
{
  if (in) {
    comp_restore(c, w, y, h, dst);
  }
  else {
    video_fill_rect(dst, (uint16_t)c * 8, fx_top + y, (uint16_t)w * 8, h, 0);
  }
}

static void fx_transition(uint8_t e, uint8_t in, uint8_t dst)
{
  int8_t   at[16], l, t, r, b;
  uint8_t  it, i, nb = fx_rows >> 3;
  for (i = 0; i < 16; ++i) {
    at[i] = tr_start[e][i];
    if (at[i] == 24) at[i] = nb - 1;
  }
  for (it = 0; it < tr_iter[e]; ++it) {
    for (i = 0; i < 16; i += 4) {
      l = at[i]; t = at[i + 1]; r = at[i + 2]; b = at[i + 3];
      if (t == b) {
        if (l < 0) l = 0;
        if (r > 39) r = 39;
        if (l <= r && t >= 0 && t < nb) {
          fx_region(in, dst, l, r - l + 1, t * 8, 8);
        }
      }
      else if (l >= 0 && l < 40 && b > t) {
        if (b >= nb) b = nb - 1;
        if (t < 0) t = 0;
        fx_region(in, dst, l, 1, t * 8, (b - t + 1) * 8);
      }
    }
    for (i = 0; i < 16; ++i) {
      at[i] += tr_step[e][i];
    }
    platform_wait_vsync();
  }
}

/* effect 128: 8x4 blocks in a scattered order (a stride that visits each once) */
static void fx_dissolve(uint8_t in, uint8_t dst)
{
  uint16_t n = 40 * (uint16_t)(fx_rows >> 2), idx = 0, k, x;
  uint8_t  y;
  for (k = 0; k < n; ++k) {
    idx += 653;
    while (idx >= n) idx -= n;
    for (x = idx, y = 0; x >= 40; x -= 40) ++y;
    fx_region(in, dst, (uint8_t)x, 1, y * 4, 4);
    if ((k & 31) == 31) platform_wait_vsync();
  }
}

void v3_fx_run(uint8_t e, uint8_t in, uint8_t dst, uint8_t top, uint8_t rows)
{
  fx_top = top;
  fx_rows = rows;
  if (e == 128) {
    fx_dissolve(in, dst);
  }
  else if (e >= 1 && e <= 4) {
    fx_transition(e - 1, in, dst);
  }
}

