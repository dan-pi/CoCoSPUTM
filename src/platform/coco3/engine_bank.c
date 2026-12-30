/* CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* engine start-up (banked part), messages and the small heap
 *
 * The banked part of the engine's start-up (engine_coco.c's main() sets up
 * the machine and calls engine_start), the fatal error and disk swap
 * messages, and the small allocator for verb names and interface strings.
 * Inventory objects have their own heap (heap_coco.c).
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
#include <stdlib.h>

#ifndef SCUMM_V3
extern volatile uint8_t frame_counter;
#include "util_random.inc"      /* (fixed memory has no room for it) */
#endif

void gfx_cursor_hide(void);
void gfx_redraw_all(void);
void irq_wait_vsync(void);
extern uint8_t engine_error;
extern uint8_t engine_stage;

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

#ifdef DBG_HUD
extern uint8_t scr_xoff_a, split_hoff;
static char hex_ch(uint8_t v)
{
  v &= 0x0F;
  return (char)(v < 10 ? '0' + v : 'A' + v - 10);
}

void dbg_hud_draw(uint8_t room, uint16_t cam, uint16_t frame)
{
  char buf[24];
  buf[0]  = 'R';
  buf[1]  = (char)('0' + (room / 10) % 10);
  buf[2]  = (char)('0' + room % 10);
  buf[3]  = ' ';
  buf[4]  = 'C';
  buf[5]  = (char)('0' + (cam / 100) % 10);
  buf[6]  = (char)('0' + (cam / 10) % 10);
  buf[7]  = (char)('0' + cam % 10);
  buf[8]  = ' ';
  buf[9]  = 'X';
  buf[10] = hex_ch(scr_xoff_a >> 4);
  buf[11] = hex_ch(scr_xoff_a);
  buf[12] = ' ';
  buf[13] = 'H';
  buf[14] = hex_ch(split_hoff >> 4);
  buf[15] = hex_ch(split_hoff);
  buf[16] = ' ';
  buf[17] = 'F';
  buf[18] = hex_ch((uint8_t)(frame >> 12));
  buf[19] = hex_ch((uint8_t)(frame >> 8));
  buf[20] = hex_ch((uint8_t)(frame >> 4));
  buf[21] = hex_ch((uint8_t)frame);
  buf[22] = 0;
  text_draw(BLK_SCREEN_A, 0, 24, buf, 14, 0);
  text_draw(BLK_SCREEN_B, 0, 24, buf, 14, 0);
}
#endif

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
#if defined(GAME_MONKEY) && !defined(GAME_PASS)
/* Monkey Island: nine answers of up to 80 letters, beside 30 verbs' names and
 * the scripts' strings (script_v3_str.c is in a code bank to make room) */
#define ARENA_SIZE 1840
#elif defined(SCUMM_V3)
#define ARENA_SIZE 1152          /* (the v3 builds' low window is full: strings, text) */
#else
#define ARENA_SIZE 1536
#endif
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

/* A message on the dialog line (both screens) until a key or a click. */
void engine_prompt(const char *msg)
{
  gfx_cursor_hide();
  video_fill_rect(BLK_SCREEN_A, 0, 0, 320, 16, 0);
  video_fill_rect(BLK_SCREEN_B, 0, 0, 320, 16, 0);
  text_draw(BLK_SCREEN_A, 0, 0, msg, 14, 0);
  text_draw(BLK_SCREEN_B, 0, 0, msg, 14, 0);
  /* ENTER, any other key or a click: emulators don't all pass ENTER on */
  input_key_pressed = 0;
  input_button_pressed = 0;
  while (!input_key_pressed && !(input_button_pressed & INPUT_BUTTON_LEFT)) {
    irq_wait_vsync();
  }
  while (input_button_pressed & INPUT_BUTTON_LEFT) {   /* not a click in the game */
    irq_wait_vsync();
  }
  input_click = 0;
  input_key_pressed = 0;
  video_fill_rect(BLK_SCREEN_A, 0, 0, 320, 16, 0);
  video_fill_rect(BLK_SCREEN_B, 0, 0, 320, 16, 0);
#ifdef SCUMM_V3
  gfx_redraw_all();                    /* (the picture may lie under it) */
#endif
}

static uint8_t ask_for_disk(uint8_t disk)
{
  char msg[] = "Insert disk 0 and press a key";
  msg[12] = (char)('0' + disk);
  engine_prompt(msg);
  return 1;
}

void sound_coco_init(void);

void engine_start(void)
{
  gfx_start();
  gamedisk_swap_hook = ask_for_disk;
  gamedisk_open(BLK_DISK_DIR);
  sound_coco_init();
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
}

