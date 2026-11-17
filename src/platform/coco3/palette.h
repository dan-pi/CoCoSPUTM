/* SPUTM-CoCo - room palette for the GIME
 *
 * The 16 colours of MEGASPUTM's palette tables (src/gfx.c, palette_red/
 * green/blue) converted to CoCo 3 RGB monitor format. The MEGA65 values are
 * stored nibble-swapped; each channel maps to the GIME's 2-bit levels and is
 * packed as R1 G1 B1 R0 G0 B0.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef SPUTM_PALETTE_H
#define SPUTM_PALETTE_H

#include "stdint.h"

/*                                  idx  name           R G B (0-3) */
#define PAL_RGB_BLACK         0x00 /*  0 black          0 0 0 */
#define PAL_RGB_BLUE          0x08 /*  1 blue           0 0 2 */
#define PAL_RGB_GREEN         0x10 /*  2 green          0 2 0 */
#define PAL_RGB_CYAN          0x18 /*  3 cyan           0 2 2 */
#define PAL_RGB_RED           0x20 /*  4 red            2 0 0 */
#define PAL_RGB_MAGENTA       0x28 /*  5 magenta        2 0 2 */
#define PAL_RGB_BROWN         0x22 /*  6 brown          2 1 0 */
#define PAL_RGB_LIGHT_GREY    0x38 /*  7 light grey     2 2 2 */
#define PAL_RGB_DARK_GREY     0x07 /*  8 dark grey      1 1 1 */
#define PAL_RGB_LIGHT_BLUE    0x0F /*  9 light blue     1 1 3 */
#define PAL_RGB_LIGHT_GREEN   0x12 /* 10 light green    0 3 0 */
#define PAL_RGB_LIGHT_CYAN    0x1B /* 11 light cyan     0 3 3 */
#define PAL_RGB_LIGHT_RED     0x27 /* 12 light red      3 1 1 */
#define PAL_RGB_LIGHT_MAGENTA 0x2D /* 13 light magenta  3 0 3 */
#define PAL_RGB_YELLOW        0x36 /* 14 yellow         3 3 0 */
#define PAL_RGB_WHITE         0x3F /* 15 white          3 3 3 */

#endif
