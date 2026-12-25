/* SPUTM-CoCo - actor drawing routines (actor_asm.asm)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef SPUTM_ACTORGFX_H
#define SPUTM_ACTORGFX_H

#include "stdint.h"

#define CANVAS_BYTES 0x4000u   /* BLK_ACTOR_WORK: 2 blocks */

void canvas_clear(uint16_t off, uint16_t len);
void actor_cel(uint16_t canvas_off, uint8_t canvas_h, uint8_t x, uint8_t y,
               const uint8_t *cel, uint8_t mirror, const uint8_t *remap);
void actor_mask(uint16_t canvas_off, uint8_t w, uint8_t h, int16_t sx, int16_t sy);
void actor_put(uint16_t canvas_off, uint8_t w, uint8_t h, int16_t sx, int16_t sy,
               uint8_t screen_block);
#ifdef SCUMM_V3_FH_PROTOTYPE
/* Prototype: viewport starts at screen_top and spans viewport_rows, both in
 * pixels. The caller must keep their sum at or below 200. */
void actor_put_fullheight(uint16_t canvas_off, uint8_t w, uint8_t h,
                          int16_t sx, int16_t sy, uint8_t screen_block,
                          uint8_t screen_top, uint8_t viewport_rows);
#endif
void comp_restore(uint8_t strip0, uint8_t strips, uint8_t row0, uint8_t rows,
                  uint8_t screen_block);
void screen_clear(uint8_t row0, uint8_t rows, uint8_t screen_block);
void view_mask_copy(uint8_t left, uint8_t first, uint8_t count);
uint16_t view_mask_object(uint8_t src_block, uint16_t src_off, uint8_t col0, uint8_t row0,
                          uint8_t cols, uint8_t rows);

#endif
