/* SCUMM v4 (Monkey Island) room blocks and box scaling.  Plain C with no
 * engine types, so tests/coco3/test_v4room.py runs the same code on the PC
 * over the game's own rooms.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. */
#pragma once

#include <stdint.h>

/* A v4 block: u32 size (header included), two letters.  A room is an "RO"
 * block of blocks; the loader is to keep them as they are on the disk, less
 * the picture (BM) and object images (OI), which leaves at most 18K with
 * all the local scripts. */
#define V4_HEADER 6
/* code starts after the header (global "SC", entry "EN", exit "EX"), and
 * after the script's number too in a local script ("LS") */
#define V4_LS_CODE 7

/* The offset from the room's start of its block `t0 t1` (for LS, the one
 * numbered `id`; else id -1), or 0.  V4_AT(o) gives a pointer to the room's
 * byte o, valid for V4_LS_CODE bytes. */
#define V4_FIND_BLOCK_BODY(room_size)                                        \
  uint16_t o = V4_HEADER;                                                    \
  while (o < (room_size) && (uint16_t)((room_size) - o) >= V4_HEADER) {      \
    const uint8_t *p = V4_AT(o);                                             \
    uint16_t n = (uint16_t)(p[0] | ((uint16_t)p[1] << 8));                   \
    if (p[2] || p[3] || n < V4_HEADER || n > (uint16_t)((room_size) - o))    \
      return 0;                       /* not a block */                      \
    if (p[4] == (uint8_t)t0 && p[5] == (uint8_t)t1 &&                        \
        (id < 0 || (n >= V4_LS_CODE && p[6] == (uint8_t)id))) return o;      \
    o = (uint16_t)(o + n);                                                   \
  }                                                                          \
  return 0;

/* A scale slot (the room's "SA" block: scale1, y1, scale2, y2; all fit a
 * byte).  Three: no room of the game uses a fourth, and there are 12 bytes
 * of fixed data for them. */
typedef struct { uint8_t s1, y1, s2, y2; } v4_scale_slot;
#define V4_SCALE_SLOTS 3

/* ScummVM getScaleFromSlot (a slot's x1 and x2 are 0 in rooms): the scale at
 * y on the line through the slot's two points, 1 to 255.  16-bit: the two
 * differences are held to 255, so their product fits. */
static uint8_t v4_slot_scale(const v4_scale_slot *s, int16_t y)
{
  uint16_t ds, dy, span, q;
  uint8_t neg = 0;
  int16_t r;
  if (y < 0) y = 0;
  if (s->y1 == s->y2) return 255;
  if (s->s2 >= s->s1) ds = (uint16_t)(s->s2 - s->s1);
  else { ds = (uint16_t)(s->s1 - s->s2); neg = 1; }
  if ((uint16_t)y >= s->y1) dy = (uint16_t)((uint16_t)y - s->y1);
  else { dy = (uint16_t)(s->y1 - (uint16_t)y); neg ^= 1; }
  if (s->y2 >= s->y1) span = (uint16_t)(s->y2 - s->y1);
  else { span = (uint16_t)(s->y1 - s->y2); neg ^= 1; }
  if (dy > 255) dy = 255;             /* (ds fits: with dy, a 16-bit product) */
  q = (uint16_t)((uint16_t)(ds * dy) / span);
  if (q > 1024) q = 1024;
  r = neg ? (int16_t)((int16_t)s->s1 - (int16_t)q) : (int16_t)(s->s1 + q);
  if (r < 1) r = 1;
  if (r > 255) r = 255;
  return (uint8_t)r;
}

/* ScummVM getScale: a box's scale word is a scale, or with bit 15 set a
 * slot's number (from 0). */
static uint8_t v4_word_scale(uint16_t w, const v4_scale_slot *slots, int16_t y)
{
  if (w & 0x8000) {
    w &= 0x7FFF;
    return w < V4_SCALE_SLOTS ? v4_slot_scale(&slots[w], y) : (uint8_t)255;
  }
  return (w == 0 || w > 255) ? (uint8_t)255 : (uint8_t)w;
}
