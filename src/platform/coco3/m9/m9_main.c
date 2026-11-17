/* SPUTM-CoCo - milestone M9 test program: the game's sound effects on the DAC
 *
 * A grid of all 120 SCUMM sound ids, 12 across and 10 down. Blue cells have
 * an effect on this demo disk, green ones a music track (played on the
 * Speech/Sound Cartridge), grey ones nothing (on another disk of the set,
 * or unused). Point with the cursor (arrow keys,
 * joystick or mouse) and press the button or CLEAR to play; the cell turns
 * white while an effect plays, yellow while music plays. A-Z play the first 26 available effects. BREAK
 * stops the sound.
 *
 * The sound bank (tools/coco3/gamesound.py) is copied into blocks from
 * BLK_SOUND_DEMO by the loader (PLAY.BAS and the SNDn chunk files).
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
#include "../sound.h"

#define BLK_SOUND_DEMO 0x08
#define COLS    12
#define ROWS    10
#define CELL_W  24
#define CELL_H  16
#define GRID_X  16
#define GRID_Y  24

uint8_t m9_bank_ok;
uint8_t m9_last_played;
uint8_t m9_num_available;
static uint8_t available[120];
static uint8_t shown_playing = SOUND_NONE;
static uint8_t shown_music = SOUND_NONE;

static void frame_hook(void)
{
  input_update();
  sound_refill();
}

static void draw_cell(uint8_t id, uint8_t colour)
{
  uint16_t x = GRID_X + (uint16_t)(id % COLS) * CELL_W;
  uint16_t y = GRID_Y + (uint16_t)(id / COLS) * CELL_H;
  video_fill_rect(BLK_SCREEN_A, x, y, CELL_W - 2, CELL_H - 2, colour);
}

static uint8_t cell_colour(uint8_t id)
{
  return available[id] == 2 ? 2 : available[id] ? 1 : 8;   /* green / blue / dark grey */
}

static uint8_t cell_at(uint16_t x, uint8_t y)
{
  uint8_t col, row;
  if (x < GRID_X || y < GRID_Y) {
    return SOUND_NONE;
  }
  col = (uint8_t)((x - GRID_X) / CELL_W);
  row = (uint8_t)((y - GRID_Y) / CELL_H);
  if (col >= COLS || row >= ROWS) {
    return SOUND_NONE;
  }
  return row * COLS + col;
}

static void play(uint8_t id)
{
  if (id < 120 && available[id]) {
    sound_play(id);
    m9_last_played = id;
  }
}

int main(void)
{
  uint8_t i, id, prev_button = 0;

  platform_init();
  for (i = 0; i < 4; ++i) {
    mmu_fill_block(BLK_SCREEN_A + i, 0x00);
  }
  video_init(BLK_SCREEN_A);

  m9_last_played = SOUND_NONE;
  m9_bank_ok = sound_init(BLK_SOUND_DEMO);
  m9_num_available = 0;
  for (id = 0; id < 120; ++id) {
    available[id] = m9_bank_ok && sound_available(id) ? 1 + sound_is_music(id) : 0;
    m9_num_available += available[id] != 0;
    draw_cell(id, cell_colour(id));
  }
  /* red bar at the top if the bank is missing */
  video_fill_rect(BLK_SCREEN_A, 0, 0, 320, 8, m9_bank_ok ? 2 : 4);

  input_init();
  cursor_init();
  platform_frame_hook = frame_hook;
  platform_start_timer();

  for (;;) {
    uint8_t key;
    platform_wait_vsync();
    cursor_erase();

    key = input_key_pressed;
    if (key) {
      input_key_pressed = 0;
      if (key == input_override_key) {
        sound_stop_all();
      }
      else if (key >= 'a' && key <= 'z') {
        uint8_t nth = key - 'a';
        for (id = 0; id < 120; ++id) {
          if (available[id] && nth-- == 0) {
            play(id);
            break;
          }
        }
      }
    }
    if ((input_button_pressed & INPUT_BUTTON_LEFT) && !prev_button) {
      play(cell_at(input_cursor_x, input_cursor_y));
    }
    prev_button = input_button_pressed & INPUT_BUTTON_LEFT;

    /* light the playing cell */
    id = sound_state ? sound_current_id : SOUND_NONE;
    if (id != shown_playing) {
      if (shown_playing != SOUND_NONE) {
        draw_cell(shown_playing, cell_colour(shown_playing));
      }
      if (id != SOUND_NONE) {
        draw_cell(id, 15);
      }
      shown_playing = id;
    }
    id = sound_music_on ? sound_music_id : SOUND_NONE;
    if (id != shown_music) {
      if (shown_music != SOUND_NONE) {
        draw_cell(shown_music, cell_colour(shown_music));
      }
      if (id != SOUND_NONE) {
        draw_cell(id, 14);
      }
      shown_music = id;
    }

    cursor_draw(BLK_SCREEN_A, input_cursor_x, input_cursor_y, cursor_cycle_colour());
  }
  return 0;
}
