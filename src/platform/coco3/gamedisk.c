/* CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* the game's own disks (see gamedisk.h)
 *
 * Layout (tools/coco3/mkgamedisks.py, format 2): raw sectors in a fixed
 * order per disk; raw sector 0 is the disk's label, and on the boot disk
 * raw sectors 1.. hold the directory: one 8-byte entry per resource.
 */

#include "gamedisk.h"
#include "fdc.h"
#include "gime.h"

#define SECTORS      18
#ifndef DISK_TRACKS
#define DISK_TRACKS  80          /* the game disks: 80-track double-sided */
#endif
#define TRACKS       DISK_TRACKS
#define FORMAT       2
#define BOOT_TRACK 34
#define DIR_TRACK    17
#define ENTRY_SIZE   8
#define SCRATCH_SLOT 4
#define SCRATCH_WIN  ((uint8_t *)0x8000)
#define LABEL_AT     0x1F00      /* where a label is read in the directory block */
#ifdef LFL_SPAN                  /* Passport: every disk of the set boots */
#define BOOT_LAYOUT(disk) 1
#define BOOTED            n           /* whichever of them was booted */
#else
#define BOOT_LAYOUT(disk) ((disk) == 1)
#define BOOTED            1
#endif

uint8_t gamedisk_game;
uint8_t gamedisk_count;
uint8_t gamedisk_current;
uint8_t gamedisk_wanted;

/* Two drives (or a CoCoSDC with two images): what each holds, as last
 * read, kept until the player is asked to swap; the one not in use is
 * looked at before asking. */
#define IN_UNKNOWN 0xFE
#define IN_NONE    0xFD                 /* no drive, or nothing turning (not
                                         * the save disk's number, $FF) */
static uint8_t disk_in[2];
uint8_t gamedisk_costumes;
uint8_t gamedisk_scripts;
uint8_t gamedisk_sounds;
uint16_t gamedisk_entries;
uint8_t (*gamedisk_swap_hook)(uint8_t disk);

static uint8_t dir_block;
static uint8_t raw_start;

#ifdef COCOSDC_SD
/* Single-image SD layout (CoCoSDC): raw sectors 0..629 sit on Side 1 of
 * tracks 0..34 (keeping Track 17 Disk BASIC directory and Track 34 SPUTM.BIN
 * intact for DOS boot), and sectors 630+ continue linearly from Track 35 Side 0
 * (LSN 1260) to the end of the image. */
#define SD_SPLIT (35u * SECTORS)

static void raw_lsn(uint16_t index, uint16_t *lsn_lo, uint8_t *lsn_hi)
{
  if (index < SD_SPLIT) {
    uint8_t t = (uint8_t)(index / SECTORS);
    *lsn_lo = (uint16_t)(t * 2 + 1) * SECTORS + (index % SECTORS);
    *lsn_hi = 0;
  } else {
    uint16_t lo = index + SD_SPLIT;
    *lsn_lo = lo;
    *lsn_hi = lo < index ? 1 : 0;
  }
}

static uint8_t raw_read_tracks(uint8_t boot, uint16_t index, uint16_t count, uint8_t block, uint16_t offset)
{
  (void)boot;
  while (count) {
    uint16_t lsn_lo;
    uint8_t lsn_hi, n;
    raw_lsn(index, &lsn_lo, &lsn_hi);
    n = count > 32 ? 32 : (uint8_t)count;
    if (index < SD_SPLIT && (uint16_t)(SD_SPLIT - index) < n) {
      n = (uint8_t)(SD_SPLIT - index);
    }
    if (sdc_read_run(lsn_lo, lsn_hi, n, block, offset)) {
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

static uint8_t raw_read_many(uint8_t boot, uint16_t index, uint16_t count, uint8_t block, uint16_t offset)
{
  return raw_read_tracks(boot, index, count, block, offset);
}
#else
/* Where raw sector `index` is: the boot disk's raw area is all of side 1,
 * then side 0 from raw_start, skipping track 17 (Disk BASIC's directory) and
 * 34 (the boot track, which DOS loads: tools/coco3/mkdsk.py), raw_start
 * always being before them; a
 * data disk's is every track, side 0 then side 1. (Passport's disks are all
 * laid out as boot disks.) */
static void raw_place(uint8_t boot, uint16_t index, uint8_t *track, uint8_t *side, uint8_t *sector)
{
  uint8_t t = (uint8_t)(index / SECTORS);
  *sector = (uint8_t)(index % SECTORS) + 1;
  if (boot) {
    if (t < TRACKS) {
      *track = t;
      *side = 1;
    }
    else {
      *track = (uint8_t)(raw_start + t - TRACKS);
      if (*track >= DIR_TRACK) {
        ++*track;
      }
      if (*track >= BOOT_TRACK) {
        ++*track;
      }
      *side = 0;
    }
  }
  else {
    *track = t >> 1;
    *side = t & 1;
  }
}

/* Read `count` raw sectors from `index` on into memory from block:offset,
 * a track's worth at a time. */
static uint8_t raw_read_tracks(uint8_t boot, uint16_t index, uint16_t count, uint8_t block, uint16_t offset)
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

/* The interrupts that move the music on are masked during transfers, which
 * would leave notes hanging: sound off (PIA1 CB2) until the read is done. */
static uint8_t raw_read_many(uint8_t boot, uint16_t index, uint16_t count, uint8_t block, uint16_t offset)
{
  uint8_t sound = *(volatile uint8_t *)0xFF23;
  uint8_t bad;
  *(volatile uint8_t *)0xFF23 = (uint8_t)(sound & 0xF7);
  bad = raw_read_tracks(boot, index, count, block, offset);
  *(volatile uint8_t *)0xFF23 = sound;
  return bad;
}
#endif

static uint8_t dir_byte(uint16_t offset)
{
  uint8_t saved = GIME_MMU(SCRATCH_SLOT) & 0x3F;
  uint8_t b;
  GIME_MMU(SCRATCH_SLOT) = dir_block;
  b = SCRATCH_WIN[offset];
  GIME_MMU(SCRATCH_SLOT) = saved;
  return b;
}

static uint16_t dir_word(uint16_t offset)
{
  return ((uint16_t)dir_byte(offset) << 8) | dir_byte(offset + 1);
}

/* Read the label of the disk in the drive (boot disks first: side 1, track
 * 0; then data disks: side 0, track 0) and return its disk number, 0 if it
 * isn't one of this game's disks. Passport has boot disks only, of any
 * number. */
static uint8_t read_label(void)
{
  uint8_t pass;
#ifdef COCOSDC_SD
  for (pass = 0; pass < 1; ++pass) {
    uint8_t ok, n;
    if (sdc_read_run(18, 0, 1, dir_block, LABEL_AT)) {
      continue;
    }
#elif defined(LFL_SPAN)
  for (pass = 0; pass < 1; ++pass) {
    uint8_t ok, n;
    if (fdc_read(0, pass == 0, 1, dir_block, LABEL_AT)) {
      continue;
    }
#else
  for (pass = 0; pass < 2; ++pass) {
    uint8_t ok, n;
    if (fdc_read(0, pass == 0, 1, dir_block, LABEL_AT)) {
      continue;
    }
#endif
    ok = dir_byte(LABEL_AT) == 'S' && dir_byte(LABEL_AT + 1) == 'P' &&
         dir_byte(LABEL_AT + 2) == 'U' && dir_byte(LABEL_AT + 3) == 'T' &&
         dir_byte(LABEL_AT + 4) == 'M' && dir_byte(LABEL_AT + 5) == FORMAT;
    if (!ok) {
      continue;
    }
    if (gamedisk_game && dir_byte(LABEL_AT + 6) != gamedisk_game) {
      return 0;                     /* another game's disk */
    }
    n = dir_byte(LABEL_AT + 7);
#ifndef LFL_SPAN
    if ((n == 1) != (pass == 0)) {
      continue;
    }
#endif
    return n;
  }
  return 0;
}

uint8_t gamedisk_open(uint8_t directory_block)
{
  uint8_t dir_sectors;
#ifdef LFL_SPAN
  uint8_t n;
#endif
  dir_block = directory_block;
  gamedisk_game = 0;
  gamedisk_wanted = 0;
  fdc_init();
#ifdef LFL_SPAN
  n = read_label();
  if (!n) {
#else
  if (read_label() != 1) {
#endif
    gamedisk_current = 0;
    fdc_motor_off();
    return GAMEDISK_NOT_BOOT;
  }
  gamedisk_current = BOOTED;
  disk_in[0] = BOOTED;
  disk_in[1] = IN_UNKNOWN;
  gamedisk_game = dir_byte(LABEL_AT + 6);
  gamedisk_count = dir_byte(LABEL_AT + 8);
  gamedisk_entries = dir_word(LABEL_AT + 9);
  gamedisk_costumes = dir_byte(LABEL_AT + 11);
  gamedisk_scripts = dir_byte(LABEL_AT + 12);
  gamedisk_sounds = dir_byte(LABEL_AT + 15);
  dir_sectors = dir_byte(LABEL_AT + 13);
  raw_start = dir_byte(LABEL_AT + 14);
  if (raw_read_many(1, 1, dir_sectors, dir_block, 0)) {
    fdc_motor_off();
    return GAMEDISK_READ_ERROR;
  }
  fdc_motor_off();
  return GAMEDISK_OK;
}

uint8_t gamedisk_label(uint8_t offset)
{
  return dir_byte(LABEL_AT + offset);
}

void gamedisk_entry(uint16_t n, gamedisk_entry_t *e)
{
  uint16_t at = n * ENTRY_SIZE;
  if (n >= gamedisk_entries) {
    e->disk = 0;
    return;
  }
  e->disk = dir_byte(at);
  e->sector = dir_word(at + 1);
  e->length = dir_word(at + 3);
  e->checksum = dir_word(at + 5);
  e->copies = dir_byte(at + 7);
}

/* The drive not in use, if it holds disk n (want: a game disk; or
 * check() says it's the one: the save disk): it becomes the drive in use.
 * A drive with nothing turning is noted and not tried again until a swap. */
uint8_t gamedisk_other_drive(uint8_t n, uint8_t (*check)(void))
{
  uint8_t d = fdc_drive, o = d ^ 1, label;
  if (disk_in[o] == IN_NONE || (disk_in[o] != IN_UNKNOWN && disk_in[o] != n)) {
    return 0;
  }
  fdc_select(o);
  if (disk_in[o] == n) {
    gamedisk_current = n;
    return 1;
  }
  if (!fdc_ready()) {
    disk_in[o] = IN_NONE;
    fdc_select(d);
    return 0;
  }
  label = check ? (check() ? n : 0) : read_label();
  disk_in[o] = label;
  if (label == n) {
    gamedisk_current = n;
    return 1;
  }
  fdc_select(d);
  return 0;
}

/* After asking for a disk: either drive may have anything in it now. */
void gamedisk_forget(void)
{
  disk_in[0] = disk_in[1] = IN_UNKNOWN;
}

void gamedisk_note(uint8_t n)
{
  disk_in[fdc_drive] = n;
}

/* Make sure disk n is in the drive in use (either drive). */
static void want_disk(uint8_t n)
{
  if (gamedisk_current == n) {
    return;
  }
  for (;;) {
    if (gamedisk_other_drive(n, 0)) {
      gamedisk_wanted = 0;
      return;
    }
    gamedisk_current = read_label();
    disk_in[fdc_drive] = gamedisk_current;
    if (gamedisk_current == n) {
      gamedisk_wanted = 0;
      return;
    }
    gamedisk_wanted = n;
    fdc_motor_off();
    if (gamedisk_swap_hook) {
      gamedisk_swap_hook(n);
    }
    gamedisk_forget();
  }
}

#ifdef SCUMM_V3
/* Read up to `max` sectors from `sector` on, to the end of its track at most, into
 * block:0 (in the order they pass the head: a track about a revolution); how
 * many came in, 0 if it won't read. */
uint8_t gamedisk_lfl_run(uint8_t disk, uint16_t sector, uint8_t max, uint8_t block, uint16_t offset)
{
#ifdef COCOSDC_SD
  uint8_t n = max;
  if (!disk || disk > gamedisk_count || block >= 0x40 || !n) return 0;
  want_disk(disk);
  if (sector < SD_SPLIT && (uint16_t)(SD_SPLIT - sector) < n) {
    n = (uint8_t)(SD_SPLIT - sector);
  }
  return raw_read_many(1, sector, n, block, offset) == 0 ? n : 0;
#else
  uint16_t total;
  uint8_t track, side, first, n;
  if (!disk || disk > gamedisk_count || block >= 0x40) return 0;
  if (BOOT_LAYOUT(disk)) {
    total = (uint16_t)(uint8_t)(2*TRACKS-2-raw_start)*SECTORS;
  } else total = (uint16_t)TRACKS*2*SECTORS;
  if (sector >= total) return 0;
  want_disk(disk);
  raw_place(BOOT_LAYOUT(disk), sector, &track, &side, &first);
  n = SECTORS + 1 - first;
  if (n > max) n = max;
  if (total - sector < n) n = (uint8_t)(total - sector);
  return raw_read_many(BOOT_LAYOUT(disk), sector, n, block, offset) == 0 ? n : 0;
#endif
}
#endif

uint16_t gamedisk_last;                /* last entry loaded (test scripts) */

uint8_t gamedisk_load(uint16_t n, uint8_t block, uint16_t offset)
{
  gamedisk_entry_t e;
  uint16_t sectors, sum, left;
  gamedisk_last = n;
  gamedisk_entry(n, &e);
  if (!e.disk) {
    return GAMEDISK_NO_ROOM;
  }
  if (gamedisk_current && gamedisk_current <= 8 &&
      (e.copies & (uint8_t)(1 << (gamedisk_current - 1)))) {
    e.disk = gamedisk_current;           /* a copy is on the disk in the drive */
  }
  want_disk(e.disk);
  sectors = (e.length >> 8) + ((e.length & 0xFF) != 0);
  if (raw_read_many(BOOT_LAYOUT(e.disk), e.sector, sectors, block, offset)) {
    return GAMEDISK_READ_ERROR;
  }
  /* checksum, a block at a time */
  sum = 0;
  left = e.length;
  while (left) {
    uint16_t room_in_block = 0x2000 - offset;
    uint16_t k = left < room_in_block ? left : room_in_block;
    sum += mem_sum(block, offset, k);
    left -= k;
    offset = 0;
    ++block;
  }
  return sum == e.checksum ? GAMEDISK_OK : GAMEDISK_BAD_SUM;
}

#if !(defined(SPUTM_BANKLINK) && defined(SCUMM_V3))   /* (the v3 engine does not use it; M3/M4 do) */
#ifndef SCUMM_V3
uint8_t gamedisk_load_room(uint8_t room, uint8_t first_block)
{
  uint8_t r;
  if (room >= GAMEDISK_MAX_ROOMS) {
    return GAMEDISK_NO_ROOM;
  }
  r = gamedisk_load(room, first_block, 0);
  fdc_motor_off();
  return r;
}
#endif
#endif
