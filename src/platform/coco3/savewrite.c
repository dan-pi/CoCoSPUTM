/* SPUTM-CoCo - saved games on an RS-DOS disk, the second half of savefs.c:
 * the disk's sectors, making the written data the file, and the messages.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "savefs.h"
#include "fdc.h"
#include "memmap.h"

void engine_prompt(const char *msg);
void diskio_motor_used(void);

uint8_t savefs_io(uint8_t track, uint8_t sector, uint8_t block, uint16_t offset, uint8_t write)
{
  uint8_t sound, bad;
  diskio_motor_used();
  sound = *(volatile uint8_t *)0xFF23;           /* no hanging notes */
  *(volatile uint8_t *)0xFF23 = (uint8_t)(sound & 0xF7);
  bad = write ? fdc_write(track, 0, sector, block, offset)
              : fdc_read(track, 0, sector, block, offset);
  *(volatile uint8_t *)0xFF23 = sound;
  return bad;
}

/* (diskio_sbuf is in low BSS, physical block BLK_ENGINE_LOW) */
uint8_t savefs_buf_io(uint8_t track, uint8_t sector, uint8_t write)
{
  if (!savefs_io(track, sector, BLK_ENGINE_LOW, (uint16_t)diskio_sbuf, write)) {
    return SV_OK;
  }
  return write && (fdc_last & 0x40) ? SV_PROTECTED : SV_ERROR;
}

static uint8_t is_entry(const uint8_t *e)
{
  uint8_t i;
  for (i = 0; i < 11 && e[i] == sv_name[i]; ++i) {
  }
  return i == 11;
}

/* One string for all the messages: each ends in a 0. */
void savefs_message(uint8_t code)
{
  const char *m = "Insert an RS-DOS save disk\0Save disk error\0Save disk full\0"
                  "Save disk directory full\0Save disk write-protected";
  const char *tail = ". Press a key";
  char text[40];
  uint8_t i = 0;
  while (code) {
    if (!*m++) {
      --code;
    }
  }
  while (*m) {
    text[i++] = *m++;
  }
  while (*tail) {
    text[i++] = *tail++;
  }
  text[i] = 0;
  engine_prompt(text);
}

uint8_t savefs_sector(uint8_t k, uint8_t write)
{
  uint8_t i, g, track, sector;
  for (i = 0; k >= 9; ++i) {
    k -= 9;
  }
  if (i >= sv_granules) {
    return write ? SV_FULL : SV_ERROR;
  }
  g = sv_chain[i];
  track = g >> 1;
  if (track >= DIR_TRACK) {
    ++track;
  }
  sector = (uint8_t)((g & 1 ? 10 : 1) + k);
  return savefs_buf_io(track, sector, write);
}

uint8_t savefs_commit(uint16_t length)
{
  uint8_t sectors = (uint8_t)((length + 255) >> 8);
  uint8_t i, g, n, r, old = 0xFF;
  uint8_t *e;

  /* the new chain into the FAT */
  if ((r = savefs_buf_io(DIR_TRACK, FAT_SECTOR, 0)) != SV_OK) {
    return r;
  }
  for (n = 0; sectors > 9; ++n) {        /* n: the last granule of the chain */
    sectors -= 9;
  }
  for (i = 0; i <= n; ++i) {
    g = sv_chain[i];
    if (diskio_sbuf[g] != 0xFF) {         /* (another disk was put in) */
      return SV_ERROR;
    }
    diskio_sbuf[g] = i < n ? sv_chain[i + 1] : (uint8_t)(0xC0 | sectors);
  }
  if ((r = savefs_buf_io(DIR_TRACK, FAT_SECTOR, 1)) != SV_OK) {
    return r;
  }

  /* the directory entry: one sector, and now it is the save */
  if ((r = savefs_buf_io(DIR_TRACK, sv_dir_sector, 0)) != SV_OK) {
    return r;
  }
  e = diskio_sbuf + sv_dir_offset;
  if (e[0] != 0 && e[0] != 0xFF) {
    if (!is_entry(e)) {
      return SV_ERROR;
    }
    old = e[13];
  }
  for (i = 0; i < 32; ++i) {
    e[i] = i < 11 ? sv_name[i] : (uint8_t)0;
  }
  e[11] = 1;                              /* a data file, binary */
  e[13] = sv_chain[0];
  i = (uint8_t)length;
  e[14] = i == 0;                         /* bytes of the last sector, 1-256 */
  e[15] = i;
  if ((r = savefs_buf_io(DIR_TRACK, sv_dir_sector, 1)) != SV_OK) {
    return r;
  }

  /* free the old one (if this fails its granules are only lost) */
  if (old != 0xFF && !savefs_buf_io(DIR_TRACK, FAT_SECTOR, 0)) {
    for (n = 0; old < GRANULES && n < GRANULES; ++n) {
      g = diskio_sbuf[old];
      diskio_sbuf[old] = 0xFF;
      old = g;
    }
    savefs_buf_io(DIR_TRACK, FAT_SECTOR, 1);
  }
  return SV_OK;
}
