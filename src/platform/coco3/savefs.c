/* SPUTM-CoCo - saved games as files on an RS-DOS (Disk BASIC) disk
 *
 * The player's own DSKINI'd disk: 35 tracks, side 0, 18 sectors of 256
 * bytes; on track 17 the FAT (sector 2: a byte for each of 68 granules of
 * 9 sectors) and the directory (sectors 3-11, 32 bytes an entry). A saved
 * game is a data file, NAMEnn.SAV (nn the slot): the engine's stream and
 * a 16-bit sum of it, as long as what was written.
 *
 * Only granules the FAT has free are written, and the old file stays until
 * the new one is complete: data, then the FAT with the new chain, then the
 * directory sector (from here it is the new save), then the old chain is
 * freed. A failure before the directory leaves the old save; after it, at
 * worst some granules stay allocated to no file.
 *
 * A disk is used only if its FAT and every file's chain make sense, and it
 * is not one of the game's own. The FAT is read into the disk scratch block
 * (used only in passing), the rest goes through diskio_sbuf.
 *
 * Here: finding the disk and the file; reading, writing and the messages are
 * in savewrite.c (two files so that each fits a code bank: see the Makefile).
 * Their constants are in their own banks (--bank-rodata): none may be passed
 * to another.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "savefs.h"
#ifdef SCUMM_V3
#include "v3_lfl_disk.h"
extern v3_lfl_disk native_lfl_disk;
#endif
#include "gamedisk.h"
#include "fdc.h"
#include "memmap.h"
#include "map.h"

/* NAME, and where the two digits of the slot are */
#if defined(GAME_PASS)
#define SV_NAME "PASSPT00SAV"
#define SV_DIGIT 6
#elif defined(GAME_MONKEY)
#define SV_NAME "MONKEY00SAV"
#define SV_DIGIT 6
#elif defined(GAME_INDY3)
#define SV_NAME "INDY00  SAV"
#define SV_DIGIT 4
#elif defined(GAME_LOOM)
#define SV_NAME "LOOM00  SAV"
#define SV_DIGIT 4
#elif defined(GAME_MM)
#define SV_NAME "MANIAC00SAV"
#define SV_DIGIT 6
#else
#define SV_NAME "ZAK00   SAV"
#define SV_DIGIT 3
#endif

#define USED       0xFE          /* (in the FAT copy: in a file's chain) */
#define FAT        ((uint8_t *)0x8000)

uint8_t  sv_granules;
uint16_t sv_length;
uint8_t  sv_dir_sector;
uint8_t sv_dir_offset;
static uint8_t sv_writing;
uint8_t sv_chain[SV_GRANS];
uint8_t sv_name[11];

static uint8_t is_name(const uint8_t *e, const uint8_t *name, uint8_t n)
{
  while (n--) {
    if (*e++ != *name++) {
      return 0;
    }
  }
  return 1;
}

/* The directory, against the FAT copy mapped at FAT: 0 if it makes no sense. */
static uint8_t sv_scan(void)
{
  uint8_t sector, i, g, v, n, mine, found = 0;
  uint8_t *e;
  for (sector = 3; sector <= 11; ++sector) {
    if (savefs_buf_io(DIR_TRACK, sector, 0)) {
      return 0;
    }
    e = diskio_sbuf;
    for (i = 0; i < 8; ++i, e += 32) {
      if (e[0] == 0 || e[0] == 0xFF) {       /* deleted, or never used */
        if (!sv_dir_sector) {
          sv_dir_sector = sector;
          sv_dir_offset = (uint8_t)(e - diskio_sbuf);
        }
        if (e[0]) {
          return 1;                          /* the end of the directory */
        }
        continue;
      }
      if (e[11] > 3 || (e[12] != 0 && e[12] != 0xFF) || e[14] > 1 ||
          is_name(e, (const uint8_t *)"SPUTM   ", 8)) {   /* a game disk */
        return 0;
      }
      mine = !found && is_name(e, sv_name, 11);
      if (mine) {
        found = 1;
        sv_dir_sector = sector;
        sv_dir_offset = (uint8_t)(e - diskio_sbuf);
      }
      g = e[13];
      for (n = 0;; ++n) {
        if (g >= GRANULES) {
          return 0;
        }
        v = FAT[g];
        if (v == USED || v == 0xFF) {        /* two files', or free */
          return 0;
        }
        FAT[g] = USED;
        if (mine && !sv_writing && n < SV_GRANS) {
          sv_chain[n] = g;
        }
        if (v >= 0xC0) {
          break;
        }
        g = v;
      }
      if (mine && !sv_writing && n < SV_GRANS && (v & 0x0F)) {
        sv_granules = n + 1;
        sv_length = (uint16_t)(uint8_t)(n * 9 + (v & 0x0F) - 1) * 256 +
                    (((uint16_t)e[14] << 8) | e[15]);
      }
    }
  }
  return 1;
}

/* Is the disk in the drive a save disk?  Then what is on it is noted. */
static uint8_t sv_check(void)
{
  uint8_t saved, g, v, ok = 1;
  sv_dir_sector = 0;
  sv_length = 0;
  sv_granules = 0;
  if (sv_writing || gamedisk_current != SAVE_DISK) {
    /* a game's data disk can look blank on track 17: see its label */
    if (savefs_buf_io(0, 1, 0) || is_name(diskio_sbuf, (const uint8_t *)"SPUTM", 5)) {
      return 0;
    }
  }
#ifdef SCUMM_V3
  native_lfl_disk.sector_valid = 0;     /* (its sectors are read ahead there) */
#endif
  if (savefs_io(DIR_TRACK, FAT_SECTOR, BLK_DISK_SCRATCH, 0, 0)) {
    return 0;
  }
  saved = (uint8_t)(MAP_MMU(SLOT_DATA0) & 0x3F);
  MAP_MMU(SLOT_DATA0) = BLK_DISK_SCRATCH;
  for (g = 0; g < GRANULES; ++g) {
    v = FAT[g];
    if (v == 0xFF) {
      if (sv_writing && sv_granules < SV_GRANS) {
        sv_chain[sv_granules++] = g;
      }
    }
    else if (v == g || (v >= GRANULES && (v < 0xC0 || v > 0xC9))) {
      ok = 0;
    }
  }
  if (ok) {
    ok = sv_scan();
  }
  MAP_MMU(SLOT_DATA0) = saved;
  return ok;
}

void savefs_open(uint8_t slot, uint8_t writing)
{
  uint8_t i;
  const char *name = SV_NAME;
  for (i = 0; i < 11; ++i) {
    sv_name[i] = name[i];
  }
  for (i = '0'; slot >= 10; ++i) {
    slot -= 10;
  }
  sv_name[SV_DIGIT] = i;
  sv_name[SV_DIGIT + 1] = (uint8_t)('0' + slot);
  sv_writing = writing;
  for (;;) {
    if (gamedisk_current != SAVE_DISK) {
      gamedisk_other_drive(SAVE_DISK, sv_check);   /* (selects it if there) */
    }
    if (sv_check()) {
      break;
    }
    fdc_motor_off();
    gamedisk_wanted = SAVE_DISK;          /* (for test scripts, as for game disks) */
    savefs_message(0);
    gamedisk_forget();
    gamedisk_current = 0;
  }
  gamedisk_current = SAVE_DISK;
  gamedisk_note(SAVE_DISK);
  gamedisk_wanted = 0;
}
