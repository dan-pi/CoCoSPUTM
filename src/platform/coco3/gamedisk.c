/* SPUTM-CoCo - the game's own disks (see gamedisk.h)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "gamedisk.h"
#include "fdc.h"
#include "gime.h"

#define SECTORS      18
#define TRACKS       40
#define DECB_TRACKS  35
#define DIR_START    16
#define DIR_SECTORS  4
#define ENTRY_SIZE   8
#define SCRATCH_SLOT 4
#define SCRATCH_WIN  ((uint8_t *)0x8000)
#define LABEL_SLOT_OFFSET 0x1C00      /* where a disk's label is read in scratch */

uint8_t gamedisk_game;
uint8_t gamedisk_count;
uint8_t gamedisk_current;
uint8_t gamedisk_wanted;
uint8_t (*gamedisk_swap_hook)(uint8_t disk);

static uint8_t scratch;

/* Where raw sector `index` is: track, side, sector 1-18. */
static void raw_place(uint8_t boot, uint16_t index, uint8_t *track, uint8_t *side, uint8_t *sector)
{
  uint8_t t = (uint8_t)(index / SECTORS);
  *sector = (uint8_t)(index % SECTORS) + 1;
  if (boot) {
    if (t < TRACKS - DECB_TRACKS) {
      *track = DECB_TRACKS + t;     /* side 0, tracks 35-39 */
      *side = 0;
    }
    else {
      *track = t - (TRACKS - DECB_TRACKS);
      *side = 1;
    }
  }
  else {
    *track = t >> 1;
    *side = t & 1;
  }
}

/* Read `count` raw sectors from `index` on into memory from block:offset,
 * a track's worth at a time. */
static uint8_t raw_read_many(uint8_t boot, uint16_t index, uint16_t count, uint8_t block, uint16_t offset)
{
  while (count) {
    uint8_t track, side, sector, n;
    raw_place(boot, index, &track, &side, &sector);
    n = SECTORS + 1 - sector;
    if (n > count) {
      n = (uint8_t)count;
    }
    if (fdc_read_run(track, side, sector, n, block, offset)) {
      return 1;
    }
    index += n;
    count -= n;
    offset += (uint16_t)n << 8;
    while (offset >= 0x2000) {
      offset -= 0x2000;
      ++block;
    }
  }
  return 0;
}

/* track, side and sector of raw sector `index` (boot disk or data disk) */
static uint8_t raw_read(uint8_t boot, uint16_t index, uint8_t block, uint16_t offset)
{
  uint8_t t = (uint8_t)(index / SECTORS);
  uint8_t sector = (uint8_t)(index % SECTORS) + 1;
  uint8_t track, side;
  if (boot) {
    if (t < TRACKS - DECB_TRACKS) {
      track = DECB_TRACKS + t;      /* side 0, tracks 35-39 */
      side = 0;
    }
    else {
      track = t - (TRACKS - DECB_TRACKS);
      side = 1;
    }
  }
  else {
    track = t >> 1;
    side = t & 1;
  }
  return fdc_read(track, side, sector, block, offset);
}

static uint8_t scratch_byte(uint16_t offset)
{
  uint8_t saved = GIME_MMU(SCRATCH_SLOT) & 0x3F;
  uint8_t b;
  GIME_MMU(SCRATCH_SLOT) = scratch;
  b = SCRATCH_WIN[offset];
  GIME_MMU(SCRATCH_SLOT) = saved;
  return b;
}

/* Read a disk's label into scratch and return its disk number (0 if it
 * isn't one of this game's disks). The boot disk's label is where its raw
 * area starts; a data disk's at track 0. Tries both. */
static uint8_t read_label(void)
{
  uint8_t pass;
  for (pass = 0; pass < 2; ++pass) {
    uint8_t ok;
    if (raw_read(pass == 0, 0, scratch, LABEL_SLOT_OFFSET)) {
      continue;
    }

    ok = scratch_byte(LABEL_SLOT_OFFSET) == 'S' && scratch_byte(LABEL_SLOT_OFFSET + 1) == 'P' &&
         scratch_byte(LABEL_SLOT_OFFSET + 2) == 'U' && scratch_byte(LABEL_SLOT_OFFSET + 3) == 'T' &&
         scratch_byte(LABEL_SLOT_OFFSET + 4) == 'M' && scratch_byte(LABEL_SLOT_OFFSET + 5) == 1;
    if (!ok) {
      continue;
    }
    if (gamedisk_game && scratch_byte(LABEL_SLOT_OFFSET + 6) != gamedisk_game) {
      return 0;                     /* another game's disk */
    }
    if ((scratch_byte(LABEL_SLOT_OFFSET + 7) == 1) != (pass == 0)) {
      continue;
    }
    return scratch_byte(LABEL_SLOT_OFFSET + 7);
  }
  return 0;
}

uint8_t gamedisk_open(uint8_t scratch_block)
{
  uint8_t i;
  scratch = scratch_block;
  gamedisk_game = 0;
  gamedisk_wanted = 0;
  fdc_init();
  if (read_label() != 1) {
    gamedisk_current = 0;
    fdc_motor_off();
    return GAMEDISK_NOT_BOOT;
  }
  gamedisk_current = 1;
  gamedisk_game = scratch_byte(LABEL_SLOT_OFFSET + 6);
  gamedisk_count = scratch_byte(LABEL_SLOT_OFFSET + 8);
  for (i = 0; i < DIR_SECTORS; ++i) {          /* label + directory to scratch offset 0 */
    if (raw_read(1, i, scratch, (uint16_t)i << 8)) {
      fdc_motor_off();
      return GAMEDISK_READ_ERROR;
    }
  }
  fdc_motor_off();
  return GAMEDISK_OK;
}

void gamedisk_entry(uint8_t room, gamedisk_entry_t *e)
{
  uint16_t at = DIR_START + (uint16_t)room * ENTRY_SIZE;
  e->disk = scratch_byte(at);
  e->sector = ((uint16_t)scratch_byte(at + 1) << 8) | scratch_byte(at + 2);
  e->length_hi = scratch_byte(at + 3);
  e->length = ((uint16_t)scratch_byte(at + 4) << 8) | scratch_byte(at + 5);
  e->checksum = ((uint16_t)scratch_byte(at + 6) << 8) | scratch_byte(at + 7);
}

/* Make sure disk n is in the drive. */
static void want_disk(uint8_t n)
{
  if (gamedisk_current == n) {
    return;
  }
  for (;;) {
    gamedisk_current = read_label();
    if (gamedisk_current == n) {
      gamedisk_wanted = 0;
      return;
    }
    gamedisk_wanted = n;
    fdc_motor_off();
    if (gamedisk_swap_hook) {
      gamedisk_swap_hook(n);
    }
  }
}

uint8_t gamedisk_load_room(uint8_t room, uint8_t first_block)
{
  gamedisk_entry_t e;
  uint16_t sectors, sum;
  uint8_t boot, block;
  uint16_t left;
  uint8_t left_hi;
  if (room >= GAMEDISK_MAX_ROOMS) {
    return GAMEDISK_NO_ROOM;
  }
  gamedisk_entry(room, &e);
  if (!e.disk) {
    return GAMEDISK_NO_ROOM;
  }
  want_disk(e.disk);
  boot = e.disk == 1;
  sectors = (uint16_t)e.length_hi << 8 | (e.length >> 8);
  if (e.length & 0xFF) {
    ++sectors;
  }
  if (raw_read_many(boot, e.sector, sectors, first_block, 0)) {
    fdc_motor_off();
    return GAMEDISK_READ_ERROR;
  }
  fdc_motor_off();
  /* checksum over the room's length, 8K at a time */
  sum = 0;
  block = first_block;
  left = e.length;
  left_hi = e.length_hi;
  while (left_hi || left) {
    uint16_t n = (left_hi || left > 0x2000) ? (uint16_t)0x2000 : left;
    sum += mem_sum(block, n);
    ++block;
    if (left < n) {
      --left_hi;
    }
    left -= n;
  }
  return sum == e.checksum ? GAMEDISK_OK : GAMEDISK_BAD_SUM;
}
