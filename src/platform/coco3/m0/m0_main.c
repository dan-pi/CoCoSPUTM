/* SPUTM-CoCo - milestone M0 test program
 *
 * Proves the toolchain and the platform basics on a 512K CoCo 3:
 *   - takes over the machine (1.79 MHz, all-RAM, MMU, GIME CoCo 3 mode)
 *   - moves a banked code module from where LOADM put it ($2000, block $39)
 *     to its home block, wipes the original, and calls it through the
 *     $2000 code window
 *   - shows 320x200x16 with the engine's room palette
 *   - runs a 60 Hz vsync interrupt that drives a moving marker
 *
 * Expected screen: 16 colour bars, a white-framed box drawn by the module
 * with a 4x4 grid of every palette colour inside, and a yellow marker
 * sliding along the bottom strip.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "../platform.h"
#include "m0_module.h"

#define MARKER_Y      180
#define MARKER_H      12
#define MARKER_W      16

int main(void)
{
  uint8_t i;
  uint16_t marker_x = 0;

  platform_init();

  /* LOADM staged the module at $2000 in Disk BASIC's block. Give it its own
   * block, wipe the staging copy, and run it from the home block. */
  mmu_copy_block(BLK_MODULES, BLK_BOOT_SLOT1);
  mmu_map(SLOT_CODE_WINDOW, BLK_MODULES);
  mmu_fill_block(BLK_BOOT_SLOT1, 0x00);
  MODULE_INIT();

  for (i = 0; i < SCREEN_BLOCKS; ++i) {
    mmu_fill_block(BLK_SCREEN_A + i, 0x00);
  }
  video_init(BLK_SCREEN_A);

  for (i = 0; i < 16; ++i) {
    video_fill_rect(BLK_SCREEN_A, (uint16_t)i * 20, 0, 20, 160, i);
  }

  M0_MODULE_DRAW_BOX(BLK_SCREEN_A);

  platform_start_timer();

  for (;;) {
    platform_wait_vsync();
    video_fill_rect(BLK_SCREEN_A, marker_x, MARKER_Y, MARKER_W, MARKER_H, 0);
    marker_x += 2;
    if (marker_x > SCREEN_WIDTH - MARKER_W) {
      marker_x = 0;
    }
    video_fill_rect(BLK_SCREEN_A, marker_x, MARKER_Y, MARKER_W, MARKER_H, 14);
  }
  return 0;
}
