/* SPUTM-CoCo - test program for pcjr_player.asm: tests/coco3/test_pcjr.py
 * puts a PCjr resource in memory and calls these, checking the AY writes
 * against tools/coco3/pcjrsound.py.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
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
