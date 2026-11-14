/* SPUTM-CoCo - milestone M3 test program: load every room from the game disks
 *
 * Reads the boot disk's directory, then loads the index and every room of
 * the game into the resource heap, disk by disk, and checks each one's
 * checksum. A 10 x 10 grid shows room numbers 0-99: dark grey no such room,
 * blue waiting, yellow loading, green loaded and checked, red bad checksum,
 * magenta read error. When a room is on another disk the bar at the top
 * shows one white mark per disk number wanted; put that disk in drive 0 and
 * press ENTER (or click).
 *
 * Status for test scripts: m3_state (0 starting, 1 loading, 2 done,
 * 3 no boot disk), m3_ok and m3_bad counts, gamedisk_wanted.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "../platform.h"
#include "../memmap.h"
#include "../input.h"

uint8_t ui_state = 0x10;  /* input.c reads it: no game here, so clicks always count */
#include "../gamedisk.h"

#define COLS    10
#define CELL_W  28
#define CELL_H  16
#define GRID_X  20
#define GRID_Y  32

#define C_NONE     8
#define C_WAITING  1
#define C_LOADING  14
#define C_OK       2
#define C_BAD      4
#define C_READ_ERR 5
#define C_WHITE    15

uint8_t m3_state;
uint16_t m3_ok;
uint16_t m3_bad;
uint8_t m3_current_room;
uint16_t m3_first_bad;

static void cell(uint8_t room, uint8_t colour)
{
  video_fill_rect(BLK_SCREEN_A, GRID_X + (uint16_t)(room % COLS) * CELL_W,
                  GRID_Y + (uint16_t)(room / COLS) * CELL_H, CELL_W - 3, CELL_H - 3, colour);
}

static void top_bar(uint8_t marks, uint8_t colour)
{
  uint8_t i;
  video_fill_rect(BLK_SCREEN_A, 0, 0, 320, 16, 0);
  for (i = 0; i < marks; ++i) {
    video_fill_rect(BLK_SCREEN_A, 8 + (uint16_t)i * 16, 4, 10, 8, colour);
  }
}

static void frame_hook(void)
{
  input_update();
}

/* Ask for a disk: marks on the top bar, wait for ENTER or a click. */
static uint8_t ask_for_disk(uint8_t disk)
{
  uint8_t prev = input_button_pressed;
  top_bar(disk, C_WHITE);
  input_key_pressed = 0;
  for (;;) {
    platform_wait_vsync();
    if (input_key_pressed == 13) {
      break;
    }
    if ((input_button_pressed & INPUT_BUTTON_LEFT) && !(prev & INPUT_BUTTON_LEFT)) {
      break;
    }
    prev = input_button_pressed;
  }
  input_key_pressed = 0;
  top_bar(0, 0);
  return 1;
}

int main(void)
{
  uint8_t i, room, d;
  gamedisk_entry_t e;

  platform_init();
  for (i = 0; i < SCREEN_BLOCKS; ++i) {
    mmu_fill_block(BLK_SCREEN_A + i, 0x00);
  }
  video_init(BLK_SCREEN_A);
  input_init();
  platform_frame_hook = frame_hook;
  platform_start_timer();

  m3_state = 0;
  if (gamedisk_open(BLK_ACTOR_WORK) != GAMEDISK_OK) {
    top_bar(20, C_BAD);
    m3_state = 3;
    for (;;) {
      platform_wait_vsync();
    }
  }
  gamedisk_swap_hook = ask_for_disk;
  for (room = 0; room < GAMEDISK_MAX_ROOMS; ++room) {
    gamedisk_entry(room, &e);
    cell(room, e.disk ? C_WAITING : C_NONE);
  }
  m3_state = 1;
  for (d = 1; d <= gamedisk_count; ++d) {
    for (room = 0; room < GAMEDISK_MAX_ROOMS; ++room) {
      uint8_t r;
      gamedisk_entry(room, &e);
      if (e.disk != d) {
        continue;
      }
      m3_current_room = room;
      cell(room, C_LOADING);
      r = gamedisk_load_room(room, BLK_HEAP_FIRST);
      if (r == GAMEDISK_OK) {
        ++m3_ok;
        cell(room, C_OK);
      }
      else {
        ++m3_bad;
        cell(room, r == GAMEDISK_BAD_SUM ? C_BAD : C_READ_ERR);
      }
    }
  }
  /* Then every costume and script, a disk at a time (M7: every resource
   * loads from every disk). Counted in m3_ok / m3_bad as well. */
  for (d = 1; d <= gamedisk_count; ++d) {
    uint16_t n;
    uint8_t pass;
    /* those whose home is this disk, then the copies of others on it
     * (gamedisk_load takes a copy from the disk in the drive) */
    for (pass = 0; pass < 2; ++pass)
    for (n = GAMEDISK_MAX_ROOMS; n < gamedisk_entries; ++n) {
      uint8_t r;
      gamedisk_entry(n, &e);
      if (pass == 0 ? e.disk != d
                    : (e.disk == d || !(e.copies & (uint8_t)(1 << (d - 1))))) {
        continue;
      }
      r = gamedisk_load(n, BLK_HEAP_FIRST, 0);
      if (r == GAMEDISK_OK) {
        ++m3_ok;
      }
      else {
        ++m3_bad;
        m3_first_bad = n;
      }
    }
  }
  top_bar(m3_bad ? 20 : 3, m3_bad ? C_BAD : C_OK);
  m3_state = 2;
  for (;;) {
    platform_wait_vsync();
  }
  return 0;
}
