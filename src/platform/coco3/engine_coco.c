/* SPUTM-CoCo - engine start-up and the small platform services
 *
 * main() sets up the machine the way MEGASPUTM's global_init() does and
 * runs vm_mainloop(). Also here: the jiffy timer (src/irq.h), utilities
 * that MEGASPUTM has in assembly or hardware (fatal errors, random numbers,
 * a small malloc), and sound calls that do nothing until the sound banks
 * are hooked up to the engine.
 *
 * This file is fixed code: the vsync hook runs from the interrupt, which
 * must never find a banked function behind a pointer.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "platform.h"
#include "memmap.h"
#include "input.h"
#include "map.h"
#include "gamedisk.h"
#include "room.h"
#include "util.h"
#include "vm.h"
#include "irq.h"
#include "gfx.h"
#include "resource.h"
#include "inventory.h"
#include "script.h"
#include "actor.h"

void bank_map(uint8_t first_block);
void zero_low_bss(void);

volatile uint8_t jiffy_quarters;
static volatile uint8_t frame_counter;

/* ---- jiffy timer -------------------------------------------------------- */

static void frame_hook(void)
{
  ++frame_counter;
  if (jiffy_quarters < 0xF0) {
    jiffy_quarters += 4;              /* 60 Hz, like the MEGA65 in NTSC */
  }
  input_update();
  if (script_watchdog < WATCHDOG_TIMEOUT) {
    ++script_watchdog;
  }
}

void gfx_cursor_refresh(void);
void gfx_cursor_hide(void);

/* The main loop waits here for each frame; the cursor is kept up to date
 * meanwhile (it is drawn in software, from here rather than from the IRQ). */
uint8_t irq_wait_for_jiffy_timer(void)
{
  static uint8_t last = 0;
  uint8_t elapsed;
  uint8_t seen = frame_counter;
  gfx_cursor_refresh();
  while (last == frame_counter) {
    if (seen != frame_counter) {
      seen = frame_counter;
      gfx_cursor_refresh();
    }
  }
  elapsed = frame_counter - last;
  last = frame_counter;
  return elapsed;
}

void irq_wait_vsync(void)
{
  uint8_t c = frame_counter;
  while (c == frame_counter) {
  }
}

/* ---- utilities ------------------------------------------------------------ */

uint8_t util_flags;
uint8_t engine_error;                 /* last fatal error, for test scripts */
uint8_t engine_stage;                 /* how far start-up got, for test scripts */

void __disable_interrupts(void)
{
  asm { orcc #$50 }
}

void __enable_interrupts(void)
{
  asm { andcc #$AF }
}

void fatal_error_int(uint8_t err)
{
  char msg[] = "Error 000";
  engine_error = err;
  msg[6] = (char)('0' + err / 100);
  msg[7] = (char)('0' + err / 10 % 10);
  msg[8] = (char)('0' + err % 10);
  asm { orcc #$50 }
  gfx_cursor_hide();
  video_fill_rect(BLK_SCREEN_A, 0, 0, 320, 16, 4);   /* both screens: either may be shown */
  video_fill_rect(BLK_SCREEN_B, 0, 0, 320, 16, 4);
  text_draw(BLK_SCREEN_A, 0, 0, msg, 15, 4);
  text_draw(BLK_SCREEN_B, 0, 0, msg, 15, 4);
  for (;;) {
  }
}

uint8_t util_random(void)
{
  static uint16_t lfsr = 0xACE1;
  uint8_t i;
  for (i = 0; i < 8; ++i) {          /* 16-bit Galois LFSR, a byte at a time */
    uint8_t lsb = (uint8_t)(lfsr & 1);
    lfsr >>= 1;
    if (lsb) {
      lfsr ^= 0xB400;
    }
  }
  return (uint8_t)(lfsr ^ frame_counter);
}

void __far *memcpy_chipram(void __far *dest, const void __far *src, size_t n)
{
  return memcpy(dest, src, n);
}

void __far *memcpy_far(void __far *dest, const void __far *src, size_t n)
{
  return memcpy(dest, src, n);
}

/* A small first-fit allocator for the engine's few dynamic strings (verb
 * names, object names). Blocks carry a 2-byte size; bit 15 marks a free one. */
#define ARENA_SIZE 1536
static uint8_t arena[ARENA_SIZE];
static uint8_t arena_ready;

void *malloc(size_t n)
{
  uint16_t at = 0;
  n = (n + 1) & ~1u;
  if (!arena_ready) {
    *(uint16_t *)arena = 0x8000 | (ARENA_SIZE - 2);
    arena_ready = 1;
  }
  while (at < ARENA_SIZE) {
    uint16_t hdr = *(uint16_t *)(arena + at);
    uint16_t size = hdr & 0x7FFF;
    if ((hdr & 0x8000) && size >= n) {
      if (size >= n + 4) {             /* split */
        *(uint16_t *)(arena + at + 2 + n) = 0x8000 | (size - n - 2);
        size = (uint16_t)n;
      }
      *(uint16_t *)(arena + at) = size;
      return (void *)(arena + at + 2);
    }
    at += 2 + size;
  }
  return 0;
}

void free(void *p)
{
  uint16_t at, hdr, next;
  if (!p) {
    return;
  }
  at = (uint16_t)((uint8_t *)p - arena) - 2;
  *(uint16_t *)(arena + at) |= 0x8000;
  /* merge free neighbours, front to back */
  at = 0;
  while (at < ARENA_SIZE) {
    hdr = *(uint16_t *)(arena + at);
    next = at + 2 + (hdr & 0x7FFF);
    if ((hdr & 0x8000) && next < ARENA_SIZE && (*(uint16_t *)(arena + next) & 0x8000)) {
      *(uint16_t *)(arena + at) = 0x8000 | ((hdr & 0x7FFF) + 2 + (*(uint16_t *)(arena + next) & 0x7FFF));
      continue;
    }
    at = next;
  }
}

/* ---- sound: not yet connected to the engine ----------------------------- */

uint8_t use_sid_sounds;

void res_load_sound(uint8_t id, uint8_t __huge *dest) { (void)id; (void)dest; }

void sound_play(uint8_t sound_id) { (void)sound_id; }
void sound_stop(uint8_t sound_id) { (void)sound_id; }
void sound_stop_music(void) {}
uint8_t sound_is_playing(uint8_t sound_id) { (void)sound_id; return 0; }
void sound_handle_play_triggers(void) {}
void sound_mute_sounds(uint8_t enable_mute) { (void)enable_mute; }
void sound_reset(void) {}
void sound_stop_finished_slots(void) {}
uint8_t sound_is_music_id(uint8_t sound_id) { (void)sound_id; return 0; }
void sound_play_music(uint8_t sound_id) { (void)sound_id; }

void c64_start_sound(uint8_t sound_id, uint8_t flags) { (void)sound_id; (void)flags; }
void c64_stop_sound(uint8_t sound_id, uint8_t flags) { (void)sound_id; (void)flags; }
void c64_stop_music(void) {}
void c64_stop_all_sounds(void) {}
uint8_t c64_sound_is_playing(uint8_t sound_id, uint8_t flags) { (void)sound_id; (void)flags; return 0; }
void c64_sound_handle_play_triggers(void) {}
uint8_t c64_get_music_timer(void) { return 0; }
void c64_mute_sounds(uint8_t mute) { (void)mute; }

/* ---- start-up ---------------------------------------------------------- */

static uint8_t ask_for_disk(uint8_t disk)
{
  char msg[] = "Insert disk 0 and press ENTER";
  msg[12] = (char)('0' + disk);
  gfx_cursor_hide();
  video_fill_rect(BLK_SCREEN_A, 0, 0, 320, 16, 0);
  video_fill_rect(BLK_SCREEN_B, 0, 0, 320, 16, 0);
  text_draw(BLK_SCREEN_A, 0, 0, msg, 14, 0);
  text_draw(BLK_SCREEN_B, 0, 0, msg, 14, 0);
  input_key_pressed = 0;
  while (input_key_pressed != 13) {
    irq_wait_vsync();
  }
  input_key_pressed = 0;
  video_fill_rect(BLK_SCREEN_A, 0, 0, 320, 16, 0);
  video_fill_rect(BLK_SCREEN_B, 0, 0, 320, 16, 0);
  return 1;
}

int main(void)
{
  engine_stage = 1;
  zero_low_bss();
  platform_keep_map = 1;
  platform_init();
  engine_stage = 2;
  map_init();
  input_init();
  platform_frame_hook = frame_hook;
  platform_start_timer();
  gamedisk_swap_hook = ask_for_disk;
  engine_stage = 3;

  res_init();
  engine_stage = 4;
  inv_init();
  engine_stage = 5;
  script_init();
  engine_stage = 6;
  actor_init();
  engine_stage = 7;
  vm_init();
  engine_stage = 8;
  vm_mainloop();
  return 0;
}
