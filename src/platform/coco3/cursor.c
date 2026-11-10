/* SPUTM-CoCo - software mouse cursor (see cursor.h)
 *
 * cursor_init and the colour cycle live here; cursor_draw and cursor_erase
 * are in cursor_asm.asm, which walks the pixel list built below. The C
 * versions ran at about 860 cycles per pixel, nearly a whole frame for the
 * 33-pixel cross; see the M2 notes in the porting plan.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "cursor.h"

#define CURSOR_SIZE 15
#define MAX_PIXELS  48

/* MEGASPUTM's cursor_cross_init (src/gfx.c): 15 rows, 3 bytes each, MSB
 * first; only the first 15 bits of a row are used. */
static const uint8_t cross_bits[CURSOR_SIZE * 3] = {
  0x01, 0x00, 0x00,
  0x01, 0x00, 0x00,
  0x05, 0x40, 0x00,
  0x03, 0x80, 0x00,
  0x01, 0x00, 0x00,
  0x20, 0x08, 0x00,
  0x10, 0x10, 0x00,
  0xF8, 0x3E, 0x00,
  0x10, 0x10, 0x00,
  0x20, 0x08, 0x00,
  0x01, 0x00, 0x00,
  0x03, 0x80, 0x00,
  0x05, 0x40, 0x00,
  0x01, 0x00, 0x00,
  0x01, 0x00, 0x00
};

/* The cross as pixel offsets from its top-left corner, read by
 * cursor_asm.asm. Kept in row order so each row is mapped once. */
uint8_t cursor_pix_dx[MAX_PIXELS];
uint8_t cursor_pix_dy[MAX_PIXELS];
uint8_t cursor_num_pix;

extern uint8_t cursor_num_saved;     /* in cursor_asm.asm */
extern uint16_t cursor_off[2 * MAX_PIXELS];   /* its fast path's offsets */
extern uint8_t cursor_fast_mode;

static uint8_t cycle_index;
static uint8_t cycle_wait;
static const uint8_t cycle_colours[4] = { 8, 7, 15, 7 };

void cursor_init(void)
{
  uint8_t row, col;
  cursor_num_pix = 0;
  for (row = 0; row < CURSOR_SIZE; ++row) {
    for (col = 0; col < CURSOR_SIZE; ++col) {
      if (cross_bits[row * 3 + (col >> 3)] & (0x80 >> (col & 7))) {
        uint8_t p;
        cursor_pix_dx[cursor_num_pix] = col;
        cursor_pix_dy[cursor_num_pix] = row;
        for (p = 0; p < 2; ++p) {      /* left edge even, then odd */
          uint8_t x = (uint8_t)(p + col);
          cursor_off[p * MAX_PIXELS + cursor_num_pix] =
            ((uint16_t)row << 8) + (x >> 1) + ((x & 1) ? 0x8000u : 0u);
        }
        ++cursor_num_pix;
      }
    }
  }
  cursor_num_saved = 0;
  cursor_fast_mode = 0;
  cycle_index = 0;
  cycle_wait = 16;
}

uint8_t cursor_cycle_colour(void)
{
  if (--cycle_wait == 0) {
    cycle_wait = 16;                /* (each change redraws the cursor) */
    cycle_index = (cycle_index + 1) & 3;
  }
  return cycle_colours[cycle_index];
}
