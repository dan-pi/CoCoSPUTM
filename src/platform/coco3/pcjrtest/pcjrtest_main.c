/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* test program for pcjr_player.asm: tests/coco3/test_pcjr.py
 * puts a PCjr resource in memory and calls these, checking the AY writes
 * against tools/coco3/pcjrsound.py.
 */
#include <coco.h>

void pjt_begin(unsigned char block, unsigned offset);
unsigned char pjt_tick(void);

int main(void)
{
  pjt_begin(0, 0);           /* (the harness calls these itself) */
  pjt_tick();
  return 0;
}
