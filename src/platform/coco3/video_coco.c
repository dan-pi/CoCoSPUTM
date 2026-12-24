/* SPUTM-CoCo - drawing on the screens from C
 *
 * The engine builds this into its graphics bank (Makefile.coco3, E_BANK3);
 * the test programs get it through platform.c.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "platform.h"
#include "memmap.h"
#include <string.h>

/* Each screen's horizontal offset in bytes (actor_asm.asm): what shows of
 * a row starts there. */
#ifdef SPUTM_BANKLINK
extern uint8_t scr_xoff_a, scr_xoff_b;
#else
#define scr_xoff_a 0                  /* (the test programs don't scroll) */
#define scr_xoff_b 0
#endif

#if SPLIT_SCROLL
extern uint8_t split_row0, split_rows;     /* sound_firq.asm */
#endif

/* The start of row y (its 256 bytes), mapped at the data window. */
static uint8_t *video_line(uint8_t screen_block, uint16_t y)
{
  uint8_t block = screen_block + (uint8_t)(y >> 5);
  mmu_map(SLOT_DATA0, block);
  return (uint8_t *)(DATA_WINDOW_ADDR + ((y & 31) << 8));
}

uint8_t *video_row(uint8_t screen_block, uint16_t y)
{
  uint8_t *p = video_line(screen_block, y);
#if SPLIT_SCROLL
  if ((uint8_t)((uint8_t)y - split_row0) >= split_rows) return p;     /* text rows are not offset */
#endif
  return p + (screen_block == BLK_SCREEN_A ? scr_xoff_a : scr_xoff_b);
}

void video_fill_rect(uint8_t screen_block, uint16_t x, uint16_t y,
                     uint16_t w, uint16_t h, uint8_t colour)
{
  uint8_t byte = (uint8_t)((colour << 4) | (colour & 0x0F));
  uint16_t bx = x >> 1;
  uint16_t bw = w >> 1;
  uint8_t save0 = mmu_current(SLOT_DATA0);
  uint8_t save1 = mmu_current(SLOT_DATA1);
  while (h--) {
    if (bw == 160) {                /* whole rows: all 256 bytes */
      memset(video_line(screen_block, y), byte, 256);
    }
    else {
      memset(video_row(screen_block, y) + bx, byte, bw);
    }
    ++y;
  }
  mmu_map(SLOT_DATA0, save0);
  mmu_map(SLOT_DATA1, save1);
}
