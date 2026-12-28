/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* The boxes of script_v3_text.c or script_v3_font.c, whichever is built.
 * GPL v3 or later, as they are. */
/* drawBox: a filled rectangle on the picture (ScummVM drawBox: absolute
 * screen y, ends included). The renderer redraws the picture, so the boxes
 * are kept and put again, in order, under the text; a room change drops
 * them. The script's corners are taken as given (top left first, on the
 * screen), and x is kept in pixel pairs (2 pixels a byte): that is what
 * the games' scripts do, and checking costs more than a bank has to spare. */
#define BOX_MAX 4
typedef struct { uint16_t x, w; uint8_t y, h, c; } box_t;
static box_t   boxes[BOX_MAX];

void v3_draw_box(int16_t x, int16_t y, int16_t x2, int16_t y2, uint8_t color)
{
  box_t *b;
  int16_t t;
  if (x > x2) { t = x; x = x2; x2 = t; }          /* (ScummVM drawBox: swap, then clip) */
  if (y > y2) { t = y; y = y2; y2 = t; }
  if (x2 < 0 || x > 319 || y2 < 0 || y > 199) {
    return;
  }
  if (x < 0) x = 0;
  if (x2 > 319) x2 = 319;
  if (y < 0) y = 0;
  if (y2 > 199) y2 = 199;
  room_check();
  x &= 0xFFFE;
  x2 |= 1;
  /* Under the picture nothing is redrawn, so draw on both screens, once:
   * Indy's fight meters are many small changes, too many to keep. */
  if (y >= 144) {
    if (color) {
      low_box = 1;
    }
    else if (!x && x2 == 319 && y <= 150) {
      low_box = 0;
    }
    video_fill_rect(BLK_SCREEN_A, x, y, x2 - x + 1, y2 - y + 1, color);
    video_fill_rect(BLK_SCREEN_B, x, y, x2 - x + 1, y2 - y + 1, color);
    return;
  }
#if defined(V3_FONTS) && !defined(GAME_PASS)
  if (!x && y2 == 199) kept_n = 0;               /* the text that stayed there goes, too (the credits' next page) */
#endif
  for (b = boxes + box_n; b-- > boxes; ) {       /* merge: a box the new one covers is gone, */
    if (b->x >= (uint16_t)x && b->x + b->w - 1 <= (uint16_t)x2 &&
        b->y >= y && (int16_t)b->y + b->h - 1 <= y2) {
      box_t *c;
      for (c = b; c < boxes + box_n - 1; ++c) *c = c[1];   /* (the rest keep their order) */
      --box_n;
    }
  }
  if (box_n == BOX_MAX) {                        /* (still full: the newest is replaced) */
    --box_n;
  }
  b = boxes + box_n++;
  b->x = (uint16_t)x;
  b->w = (uint16_t)x2 - b->x + 1;
  b->y = (uint8_t)y;
  b->h = (uint8_t)(y2 - y + 1);
  b->c = color;
  gfx_overlay_dirty(4, 1);
}

static void boxes_draw(uint8_t scr)
{
  box_t *b;
  for (b = boxes; b < boxes + box_n; ++b) {
    video_fill_rect(scr, b->x, (uint16_t)b->y, b->w, b->h, b->c);
  }
}

