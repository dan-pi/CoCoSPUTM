/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Host check of script_v3_fx.c: every effect must cover the whole picture. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
extern void v3_fx_run(uint8_t e, uint8_t in, uint8_t dst, uint8_t top, uint8_t rows);
static unsigned char hit[40][200];   /* [column][pixel row] */
static int bad;
void comp_restore(uint8_t c, uint8_t w, uint8_t y, uint8_t h, uint8_t dst)
{
  for (int i = 0; i < w; ++i)
    for (int j = 0; j < h; ++j) { if (c + i >= 40) bad = 1; else ++hit[c + i][y + j]; }
}
void video_fill_rect(uint8_t dst, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t col)
{
  extern uint8_t test_top;
  comp_restore(x / 8, w / 8, y - test_top, h, dst);
}
void platform_wait_vsync(void) {}
uint8_t test_top = 16;
int main(void)
{
  uint8_t rows[2] = { 128, 144 };
  for (int r = 0; r < 2; ++r)
    for (int in = 0; in < 2; ++in)
      for (int e = 0; e < 140; ++e) {
        int expect = (e >= 1 && e <= 4) || e == 128;
        memset(hit, 0, sizeof hit); bad = 0;
        v3_fx_run(e, in, 0, test_top, rows[r]);
        int missing = 0;
        for (int c = 0; c < 40; ++c) for (int y = 0; y < rows[r]; ++y) if (!hit[c][y]) ++missing;
        for (int c = 0; c < 40; ++c) for (int y = rows[r]; y < 200; ++y) if (hit[c][y]) bad = 1;
        if (!expect) { if (missing != 40 * rows[r] || bad) { printf("effect %d should be a cut\n", e); return 1; } continue; }
        if (missing || bad) { printf("effect %d rows %d in %d: %d missing, bad %d\n", e, rows[r], in, missing, bad); return 1; }
      }
  printf("ok\n");
  return 0;
}
