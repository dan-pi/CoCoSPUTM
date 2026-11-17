/* SPUTM-CoCo - milestone M4 test program: room viewer
 *
 * Loads each room from the game disks, decodes its picture and mask and
 * shows it in the play area with the game's screen layout around it (the
 * dialog line, the sentence line, sample verbs and the inventory arrows,
 * in the 8x8 font).
 *
 *   , or <    scroll left        . or >    scroll right
 *   SPACE     next room          P         previous room
 *   O         objects on/off     M         show the mask
 *   A         slideshow: every room, scrolled end to end, with objects
 *
 * Objects are all drawn when on (the game itself draws only those whose
 * state says so; that comes with the scripts in M5).
 *
 * Status for test scripts: m4_state (0 starting, 1 viewing, 2 slideshow
 * done, 3 no boot disk), m4_rooms (rooms shown), m4_sum[room] (strip
 * checksum with objects, after the slideshow), m4_bad (rooms that failed to
 * load), gamedisk_wanted.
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
#include "../room.h"

#define SCR BLK_SCREEN_A

#define C_BLACK  0
#define C_GREEN  2
#define C_RED    4
#define C_LGREY  7
#define C_DGREY  8
#define C_LBLUE  9
#define C_YELLOW 14
#define C_WHITE  15

uint8_t m4_state;
uint8_t m4_rooms;
uint8_t m4_bad;
uint16_t m4_sum[GAMEDISK_MAX_ROOMS];

static uint8_t room;
static uint8_t width_strips;
static uint8_t camera;
static uint8_t objects_on;
static uint8_t mask_on;
static uint8_t num_objects;
static char line[41];

static void frame_hook(void)
{
  input_update();
}

/* ---- text ----------------------------------------------------------- */

static void put_dec(char *p, uint16_t v, uint8_t digits)
{
  p += digits;
  while (digits--) {
    *--p = (char)('0' + v % 10);
    v /= 10;
  }
}

static void clear_row(uint8_t row)
{
  video_fill_rect(SCR, 0, (uint16_t)row * 8, 320, 8, C_BLACK);
}

static void say(uint8_t row, const char *s, uint8_t colour)
{
  clear_row(row);
  text_draw(SCR, 0, row, s, colour, C_BLACK);
}

static const char *const verbs[] = {
  "Push", "Open", "Walk to", "Read", "Turn on",
  "Pull", "Close", "Pick up", "Use", "Turn off",
  "Give", "Go to", "What is", "Unlock", "New kid"
};

static void draw_interface(void)
{
  uint8_t i;
  for (i = 19; i < 25; ++i) {
    clear_row(i);
  }
  text_draw(SCR, 0, 18, "Walk to", C_LBLUE, C_BLACK);
  for (i = 0; i < 15; ++i) {
    text_draw(SCR, (uint8_t)((i & 3) * 10), (uint8_t)(19 + i / 4), verbs[i], C_GREEN, C_BLACK);
  }
  text_draw(SCR, 19, 23, "\xfc\xfd", C_WHITE, C_BLACK);
  text_draw(SCR, 19, 24, "\xfe\xff", C_WHITE, C_BLACK);
  text_draw(SCR, 0, 23, ",. scroll  O objs", C_DGREY, C_BLACK);
  text_draw(SCR, 0, 24, "SPC/P room M mask", C_DGREY, C_BLACK);
  text_draw(SCR, 22, 24, "A all rooms", C_DGREY, C_BLACK);
}

static void status_line(void)
{
  uint8_t i;
  const char *s = "Room NN  width NNN  objects NN";
  for (i = 0; s[i]; ++i) {
    line[i] = s[i];
  }
  line[i] = 0;
  put_dec(line + 5, room, 2);
  put_dec(line + 15, (uint16_t)width_strips * 8, 3);
  put_dec(line + 28, num_objects, 2);
  say(0, line, C_WHITE);
  clear_row(1);
  if (objects_on) {
    text_draw(SCR, 0, 1, "objects shown", C_YELLOW, C_BLACK);
  }
  if (mask_on) {
    text_draw(SCR, 20, 1, "mask", C_YELLOW, C_BLACK);
  }
}

/* ---- disk swaps ------------------------------------------------------- */

static uint8_t ask_for_disk(uint8_t disk)
{
  uint8_t prev = input_button_pressed;
  const char *s = "Insert disk   and press ENTER";
  uint8_t i;
  for (i = 0; s[i]; ++i) {
    line[i] = s[i];
  }
  line[i] = 0;
  line[12] = (char)('0' + disk);
  say(0, line, C_YELLOW);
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
  clear_row(0);
  return 1;
}

/* ---- rooms -------------------------------------------------------------- */

/* Word at an offset of the loaded room (header words are big-endian on the
 * game disks; see mkgamedisks.py). */
static uint16_t room_word(uint16_t off)
{
  uint8_t save = mmu_current(SLOT_DATA0);
  uint8_t save1 = mmu_current(SLOT_DATA1);
  uint8_t *p;
  uint16_t v;
  mmu_map(SLOT_DATA0, BLK_HEAP_FIRST + (off >> 13));
  mmu_map(SLOT_DATA1, BLK_HEAP_FIRST + (off >> 13) + 1);
  p = (uint8_t *)(DATA_WINDOW_ADDR + (off & 0x1FFF));
  v = (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
  mmu_map(SLOT_DATA0, save);
  mmu_map(SLOT_DATA1, save1);
  return v;
}

static uint8_t room_byte(uint16_t off)
{
  return (uint8_t)(room_word(off) >> 8);
}

/* Offset of the first object header: an image offset at or past it is no
 * image (a hotspot that is part of the background). */
static uint16_t first_object_header(void)
{
  uint16_t first = 0xFFFF;
  uint8_t i;
  for (i = 0; i < num_objects; ++i) {
    uint16_t at = 28 + 2 * (uint16_t)num_objects + 2 * (uint16_t)i;
    uint16_t hdr = room_byte(at) | ((uint16_t)room_byte(at + 1) << 8);
    if (hdr < first) {
      first = hdr;
    }
  }
  return first;
}

static void draw_objects(void)
{
  uint8_t i;
  uint16_t first = first_object_header();
  for (i = 0; i < num_objects; ++i) {
    uint16_t img = room_word(28 + 2 * (uint16_t)i);
    uint16_t at = 28 + 2 * (uint16_t)num_objects + 2 * (uint16_t)i;
    uint16_t hdr = room_byte(at) | ((uint16_t)room_byte(at + 1) << 8);   /* lsb, msb */
    uint8_t x = room_byte(hdr + 7);
    uint8_t y = room_byte(hdr + 8) & 0x1F;
    uint8_t w = room_byte(hdr + 9);
    uint8_t h = room_byte(hdr + 13) >> 3;
    if (!img || img >= first || !w || !h || x >= width_strips || y >= 16) {
      continue;
    }
    room_decode(BLK_HEAP_FIRST, img, x, (uint8_t)(y * 8), (uint16_t)w * 8, (uint8_t)(h * 8));
  }
}

static void decode_room(void)
{
  uint16_t width = room_word(4);
  width_strips = (uint8_t)(width / 8);
  num_objects = room_byte(20);
  room_decode(BLK_HEAP_FIRST, room_word(10), 0, 0, width, ROOM_ROWS);
  room_decode_mask(BLK_HEAP_FIRST, room_word(12), width_strips);
  if (objects_on) {
    draw_objects();
  }
}

static void show(void)
{
  room_blit(camera, SCR, ROOM_SCREEN_ROW, mask_on);
}

/* Zero the memory after the room (to the end of the next block), so an
 * object image that runs past the room's data (Zak room 34 has one) reads
 * zeros rather than whatever was there before. */
static void pad_room(uint8_t r)
{
  gamedisk_entry_t e;
  uint8_t save = mmu_current(SLOT_DATA0);
  uint8_t blk;
  uint16_t off;
  uint8_t *p;
  gamedisk_entry(r, &e);
  blk = (uint8_t)(BLK_HEAP_FIRST + (e.length >> 13));
  off = e.length & 0x1FFF;
  mmu_map(SLOT_DATA0, blk);
  for (p = (uint8_t *)DATA_WINDOW_ADDR + off; p != (uint8_t *)(DATA_WINDOW_ADDR + 0x2000); ++p) {
    *p = 0;
  }
  mmu_map(SLOT_DATA0, save);
  mmu_fill_block((uint8_t)(blk + 1), 0x00);
}

static uint8_t load_room(uint8_t r)
{
  uint8_t err;
  say(0, "Loading...", C_LGREY);
  err = gamedisk_load_room(r, BLK_HEAP_FIRST);
  if (err != GAMEDISK_OK) {
    say(0, "Load failed", C_RED);
    ++m4_bad;
    return 0;
  }
  pad_room(r);
  room = r;
  camera = 0;
  decode_room();
  status_line();
  show();
  return 1;
}

/* Next (dir 1) or previous (dir 255) room that exists. */
static uint8_t step_room(uint8_t from, uint8_t dir)
{
  gamedisk_entry_t e;
  uint8_t r = from, n;
  for (n = 0; n < GAMEDISK_MAX_ROOMS; ++n) {
    r = (uint8_t)(r + dir);
    if (r >= GAMEDISK_MAX_ROOMS) {
      r = dir == 1 ? 1 : GAMEDISK_MAX_ROOMS - 1;
    }
    if (r == 0) {
      continue;
    }
    gamedisk_entry(r, &e);
    if (e.disk) {
      return r;
    }
  }
  return from;
}

static void slideshow(void)
{
  uint8_t r = 0, first, i;
  objects_on = 1;
  mask_on = 0;
  r = step_room(0, 1);
  first = r;
  do {
    if (load_room(r)) {
      ++m4_rooms;
      m4_sum[r] = room_strip_sum(width_strips);
      while (camera + 40 < width_strips) {
        ++camera;
        show();
      }
      for (i = 0; i < 30; ++i) {
        platform_wait_vsync();
      }
    }
    r = step_room(r, 1);
  } while (r > first);
  m4_state = 2;
}

int main(void)
{
  uint8_t i, k;

  platform_init();
  for (i = 0; i < SCREEN_BLOCKS; ++i) {
    mmu_fill_block(SCR + i, 0x00);
  }
  video_init(SCR);
  input_init();
  platform_frame_hook = frame_hook;
  platform_start_timer();

  m4_state = 0;
  if (gamedisk_open(BLK_ACTOR_WORK) != GAMEDISK_OK) {
    say(0, "Not a game boot disk", C_RED);
    m4_state = 3;
    for (;;) {
      platform_wait_vsync();
    }
  }
  gamedisk_swap_hook = ask_for_disk;
  draw_interface();
  load_room(step_room(0, 1));
  m4_state = 1;
  for (;;) {
    platform_wait_vsync();
    k = input_key_pressed;
    if (!k) {
      continue;
    }
    input_key_pressed = 0;
    if (k == ',' || k == '<') {
      if (camera) {
        --camera;
        show();
      }
    }
    else if (k == '.' || k == '>') {
      if (camera + 40 < width_strips) {
        ++camera;
        show();
      }
    }
    else if (k == ' ') {
      load_room(step_room(room, 1));
    }
    else if (k == 'p') {
      load_room(step_room(room, 255));
    }
    else if (k == 'o') {
      objects_on ^= 1;
      decode_room();
      status_line();
      show();
    }
    else if (k == 'm') {
      mask_on ^= 1;
      status_line();
      show();
    }
    else if (k == 'a') {
      slideshow();
    }
  }
  return 0;
}
