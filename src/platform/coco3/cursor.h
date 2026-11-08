/* SPUTM-CoCo - software mouse cursor
 *
 * MEGASPUTM's crosshair (15x15, hotspot at the centre) drawn into the
 * 320x200x16 screen. Only the pixels of the cross are touched: each draw
 * saves the bytes underneath, and cursor_erase puts them back.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef SPUTM_CURSOR_H
#define SPUTM_CURSOR_H

#include "stdint.h"

void cursor_init(void);

/* Draw the cross with its hotspot at (x, y) in palette colour `colour`. */
void cursor_draw(uint8_t screen_block, uint16_t x, uint8_t y, uint8_t colour);

/* Restore what the last cursor_draw covered. Safe to call when not drawn. */
void cursor_erase(void);

/* Colour cycle used by MEGASPUTM: 8, 7, 15, 7, changing every 8 frames. */
uint8_t cursor_cycle_colour(void);

#endif
