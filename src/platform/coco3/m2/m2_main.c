/* SPUTM-CoCo - milestone M2 test program: input and software cursor
 *
 * Shows colour bars with MEGASPUTM's crosshair cursor on top, moved by the
 * arrow keys and by a joystick or Tandy mouse in the right port.
 *   - Holding the button (or CLEAR) paints white dots under the cursor.
 *   - Every new key press is shown as a box in the top left whose colour is
 *     the key code's low 4 bits; the code is kept in m2_last_key.
 *   - M switches between joystick and mouse mode; the box under the key box
 *     shows which (blue = joystick, green = mouse).
 * The cursor is erased and redrawn once per frame, so the bars must come
 * back intact wherever it has been.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "../platform.h"
#include "../input.h"

uint8_t ui_state = 0x10;  /* input.c reads it: no game here, so clicks always count */
#include "../cursor.h"

uint8_t m2_last_key;
uint16_t m2_frames;

static void show_status(void)
{
  video_fill_rect(BLK_SCREEN_A, 4, 4, 16, 10, m2_last_key & 0x0F);
  video_fill_rect(BLK_SCREEN_A, 4, 16, 16, 4,
                  input_device == INPUT_DEVICE_MOUSE ? 10 : 9);
}

int main(void)
{
  uint8_t i;

  platform_init();
  for (i = 0; i < SCREEN_BLOCKS; ++i) {
    mmu_fill_block(BLK_SCREEN_A + i, 0x00);
  }
  video_init(BLK_SCREEN_A);
  for (i = 0; i < 16; ++i) {
    video_fill_rect(BLK_SCREEN_A, (uint16_t)i * 20, 24, 20, 176, i);
  }

  m2_last_key = 0;
  show_status();
  input_init();
  cursor_init();
  platform_frame_hook = input_update;
  platform_start_timer();

  for (;;) {
    uint8_t key;
    platform_wait_vsync();
    ++m2_frames;
    cursor_erase();

    key = input_key_pressed;
    if (key) {
      input_key_pressed = 0;          /* the engine does this too */
      if (key == 'm') {
        input_device ^= 1;
      }
      m2_last_key = key;
      show_status();
    }
    if (input_button_pressed & INPUT_BUTTON_LEFT) {
      uint16_t x = input_cursor_x & 0xFFFE;
      if (x > SCREEN_WIDTH - 2) {
        x = SCREEN_WIDTH - 2;
      }
      video_fill_rect(BLK_SCREEN_A, x, input_cursor_y, 2, 1, 15);
    }

    cursor_draw(BLK_SCREEN_A, input_cursor_x, input_cursor_y, cursor_cycle_colour());
  }
  return 0;
}
