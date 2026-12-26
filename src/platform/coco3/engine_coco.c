/* SPUTM-CoCo - engine start-up and the small platform services
 *
 * main() sets up the machine the way MEGASPUTM's global_init() does and
 * runs vm_mainloop(). Also here: the jiffy timer (src/irq.h), utilities
 * that MEGASPUTM has in assembly or hardware (fatal errors, random numbers,
 * a small malloc), and sound calls that do nothing until the sound banks
 * are hooked up to the engine.
 *
 * This file is fixed code: the vsync hook runs from the interrupt, which
 * must never find a banked function behind a pointer. Everything that need
 * not be fixed is in engine_bank.c (the fixed block is the tightest part
 * of the memory map).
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
#include "gime.h"
#include "resource.h"
#include "inventory.h"
#include "script.h"
#include "actor.h"
#ifdef SCUMM_V3
#include "objects_v3.h"
#endif

void bank_map(uint8_t first_block);
void zero_low_bss(void);

volatile uint8_t jiffy_quarters;
static volatile uint8_t frame_counter;

/* ---- jiffy timer -------------------------------------------------------- */

extern uint8_t sound_coco_ready;
void sound_coco_tick(void);

/* A screen to show at this vsync (gfx_coco.c show_screen). */
volatile uint8_t flip_pending;
#ifdef PERF_STATS
volatile uint8_t perf_flip_counter;
volatile uint8_t perf_vsync_lo, perf_vsync_hi;
#endif
uint16_t flip_addr8;
uint8_t flip_hoff;                    /* its horizontal offset, with HVEN */

/* On a 50 Hz (PAL) CoCo 3 (platform.c video_50hz) every 5th frame counts
 * twice: 6 ticks in 5 frames, so the game's timers and the music run at
 * their 60 Hz speed. */
static uint8_t pal_phase;
#if SPLIT_SCROLL
extern uint8_t split_hoff;            /* sound_firq.asm */
extern volatile uint8_t split_due;
/* A pan steps a strip (8 pixels, $FF9F by 2) per update: show it in two
 * halves, the new screen first 4 pixels short of its place. The strip that
 * shows at the trailing edge was in view when this screen was last drawn. */
static uint8_t pan_to;                /* the offset the last flip asked for */
static uint8_t pan_left;              /* fields until the second half */
static uint8_t pan_age;               /* fields since the last flip */
#endif

#ifdef SCUMM_V3
/* Screen shake (roomOps): ScummVM's lines up, a new one every 2 fields.
 * Meanwhile the GIME shows fewer lines (192; Loom 200), so what moves into
 * view at the bottom is still screen and not the data kept after it. */
static uint8_t shake;                 /* 0: off; else 2 x position + 1... */

void gfx_shake(uint8_t on)
{
#ifdef GAME_LOOM
  GIME_VRES = on ? VRES_320x200x16 : VRES_320x225x16;
#else
  GIME_VRES = on ? 0x1E : VRES_320x200x16;
#endif
  shake = on;
  if (!on) {
    GIME_VOFF_HI = (uint8_t)(flip_addr8 >> 8);
    GIME_VOFF_LO = (uint8_t)flip_addr8;
  }
}
#endif

static void frame_hook(void)
{
  uint8_t ticks = 1;
#ifdef PERF_STATS
  if (++perf_vsync_lo == 0) ++perf_vsync_hi;
#endif
  if (video_50hz && ++pal_phase == 5) {
    pal_phase = 0;
    ticks = 2;
  }
  if (flip_pending) {
    GIME_VOFF_HI = (uint8_t)(flip_addr8 >> 8);
    GIME_VOFF_LO = (uint8_t)flip_addr8;
#if SPLIT_SCROLL
    {
      uint8_t d = (uint8_t)(flip_hoff - pan_to);
      pan_to = split_hoff = flip_hoff;
      pan_left = 0;
      if (d == 2 || d == 0xFE) {
        split_hoff = (uint8_t)(flip_hoff - (d == 2 ? 1 : 0xFF));
        pan_left = (uint8_t)(pan_age >> 1);    /* half an update later */
        if (pan_left > 12) pan_left = 12;
        if (!pan_left) pan_left = 1;
      }
      pan_age = 0;
    }
#else
    GIME_HOFF = flip_hoff;
#endif
    flip_pending = 0;
#ifdef PERF_STATS
    ++perf_flip_counter;                /* actual presented screen flips */
#endif
  }
#if SPLIT_SCROLL
  else if (pan_left && !--pan_left) {
    split_hoff = pan_to;
  }
  if (pan_age != 0xFF) ++pan_age;
  split_due = 1;          /* (the sound tick arms the timer) */
#endif
#ifdef SCUMM_V3
  if (shake) {
    static const uint8_t lines[8] = { 0, 1, 2, 1, 0, 2, 3, 1 };
    uint16_t a = flip_addr8 + ((uint16_t)lines[(shake >> 1) & 7] << 5);
    GIME_VOFF_HI = (uint8_t)(a >> 8);
    GIME_VOFF_LO = (uint8_t)a;
    if (!++shake) shake = 16;
  }
#endif
  frame_counter += ticks;
  if (jiffy_quarters < 0xF0) {
    jiffy_quarters += ticks << 2;     /* 60 Hz, like the MEGA65 in NTSC */
  }
#if SPLIT_SCROLL
  if (sound_coco_ready) {
    sound_coco_tick();                /* the sound bank, through its thunk */
    if (ticks == 2) {
      sound_coco_tick();
    }
  }
  input_update();
#else
  input_update();
  if (sound_coco_ready) {
    sound_coco_tick();                /* the sound bank, through its thunk */
    if (ticks == 2) {
      sound_coco_tick();
    }
  }
#endif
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

/* ---- sound: sound_coco.c (bank 4) has the game's calls; the C64 ones
 * are for MEGASPUTM's SID option and do nothing here. */

uint8_t use_sid_sounds;

void res_load_sound(uint8_t id, uint8_t __huge *dest) { (void)id; (void)dest; }

void c64_start_sound(uint8_t sound_id, uint8_t flags) { (void)sound_id; (void)flags; }
void c64_stop_sound(uint8_t sound_id, uint8_t flags) { (void)sound_id; (void)flags; }
void c64_stop_music(void) {}
void c64_stop_all_sounds(void) {}
uint8_t c64_sound_is_playing(uint8_t sound_id, uint8_t flags) { (void)sound_id; (void)flags; return 0; }
void c64_sound_handle_play_triggers(void) {}
uint8_t c64_get_music_timer(void) { return 0; }
void c64_mute_sounds(uint8_t mute) { (void)mute; }

/* ---- start-up ---------------------------------------------------------- */

void engine_start(void);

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
  engine_start();                 /* the rest is banked: engine_bank.c */
  return 0;
}

#ifdef SCUMM_V3
/* A v3 state is a number: a child object wants its parent in exactly state
 * 1 or 0 (ScummVM drawRoomObjects), so 2 or more matches neither. In fixed
 * code (the object table's readers' bank is full); slot 4 as v3_obj_byte. */
uint8_t v3_obj_state_is(struct object_code *hdr, uint8_t want)
{
  uint16_t obj = OBJ_ID(hdr);    /* (before slot 4, where hdr may be) */
  uint8_t saved = GIME_MMU(4) & 0x3F;
  uint8_t b;
  GIME_MMU(4) = BLK_V3_OBJECTS;
  b = ((uint8_t *)0x8000)[(obj << 2) + V3_OBJ_OWNER_STATE];
  GIME_MMU(4) = saved;
  return (uint8_t)(b >> 4) == (uint8_t)(want ? 1 : 0);
}
#endif
