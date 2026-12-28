/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* M0 banked test module
 *
 * Runs from the $2000 code window and calls back into the main program
 * (video_fill_rect), which proves symbols resolve across the two links.
 */

#include "m0_module.h"

#define BOX_X 100
#define BOX_Y 30
#define BOX_W 120
#define BOX_H 100

/* Initialised global: proves the module init entry ran its initgl code. */
static uint8_t frame_colour = 15;

void m0_draw_box(uint8_t screen_block)
{
  uint8_t c;

  video_fill_rect(screen_block, BOX_X, BOX_Y, BOX_W, BOX_H, frame_colour);
  video_fill_rect(screen_block, BOX_X + 4, BOX_Y + 4, BOX_W - 8, BOX_H - 8, 0);

  /* 4x4 grid of all 16 palette entries, 24x20 pixels each */
  for (c = 0; c < 16; ++c) {
    uint16_t cx = BOX_X + 12 + (uint16_t)(c & 3) * 24;
    uint16_t cy = BOX_Y + 10 + (uint16_t)(c >> 2) * 20;
    video_fill_rect(screen_block, cx, cy, 22, 18, c);
  }
}
