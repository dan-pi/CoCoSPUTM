/* CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* loader (SPUTM.BIN on the boot disk)
 *
 * LOADM"SPUTM":EXEC loads this at $4000 under Disk BASIC. It reads the
 * boot disk's directory, puts each of the engine's images (made by
 * tools/coco3/engineimg.py, stored by mkgamedisks.py) into its memory
 * blocks, and jumps into the engine. It never returns to BASIC: the engine
 * takes over blocks $39, $3B and $3F, which hold BASIC's own memory.
 *
 * Messages go to Disk BASIC's text screen at $0400.
 */

#include "../memmap.h"
#include "../gamedisk.h"
#include "../fdc.h"

void loader_stack(void (*fn)(void));
void loader_go(uint16_t entry);

uint8_t loader_state;            /* for test scripts: 1 loading, 2 started, 3+ errors */
uint8_t cpu_is_6309;             /* 0: the loader runs as 6809 code (fdc_asm reads
                                    it); the engine's platform_init finds the CPU */

static void say(const char *s)
{
  uint8_t *screen = (uint8_t *)0x0400 + 32 * 10;
  uint8_t i;
  for (i = 0; i < 32; ++i) {
    uint8_t c = *s ? (uint8_t)*s++ : ' ';
    if (c >= 'a' && c <= 'z') {
      c -= 32;
    }
    screen[i] = c >= '@' ? (uint8_t)(c & 0x3F) : (uint8_t)(c | 0x40);
  }
}

static void stop(const char *s, uint8_t state)
{
  loader_state = state;
  fdc_motor_off();
  say(s);
  for (;;) {
  }
}

static void run(void)
{
  uint8_t n, i, first_lo;
  uint16_t first, entry;
  loader_state = 1;
  say("LOADING SPUTM");
  if (gamedisk_open(BLK_ACTOR_WORK + 1) != GAMEDISK_OK) {
    stop("NOT A SPUTM BOOT DISK", 3);
  }
  n = gamedisk_label(16);
  if (!n) {
    stop("NO ENGINE ON THIS DISK", 4);
  }
  entry = ((uint16_t)gamedisk_label(17) << 8) | gamedisk_label(18);
  first = gamedisk_entries - n;
  for (i = 0; i < n; ++i) {
    /* the label is overwritten by nothing here: all images are on the disk booted from */
    first_lo = gamedisk_label((uint8_t)(19 + i));
    if (gamedisk_load(first + i, first_lo, 0) != GAMEDISK_OK) {
      stop("ENGINE LOAD FAILED", 5);
    }
    if (13 + i < 32) {
      ((uint8_t *)0x0400 + 32 * 10)[13 + i] = '.' | 0x40;
    }
  }
  fdc_motor_off();
  loader_state = 2;
  loader_go(entry);
}

int main(void)
{
  loader_stack(run);
  return 0;
}
