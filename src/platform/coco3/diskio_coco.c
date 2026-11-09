/* SPUTM-CoCo - the engine's disk calls (src/diskio.h) on the CoCo 3
 *
 * MEGASPUTM reads its LFL files from D81 images through the MEGA65's
 * floppy controller. Here every resource is a directory entry on the
 * game's own disks (gamedisk.c, format 2), read straight into the resource
 * heap. Disk swaps are asked for through gamedisk_swap_hook.
 *
 * Saved games go on a save disk of their own (made by mkgamedisks.py with
 * the game disks, as MEGASPUTM has ZAKSAVES.D81): raw sectors in track
 * order like a data disk, a label in sector 0 (disk number $FF), then
 * SAVE_SLOTS slots of SLOT_SECTORS sectors: a header sector ("SAVE", the
 * length, big-endian) and the saved stream. The engine names a slot by the
 * last character of the file name ("ZAK.SAV.3" is slot 3).
 *
 * Writing: the engine only names the file when it closes it, so the stream
 * is gathered in the free blocks BLK_FREE_FIRST... (24K) and written out
 * then. Reading goes sector by sector through a buffer in the engine's
 * always-mapped data block. Whatever the caller has mapped stays mapped.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "diskio.h"
#include "resource.h"
#include "index.h"
#include "vm.h"
#include "util.h"
#include "platform.h"
#include "memmap.h"
#include "gamedisk.h"
#include "fdc.h"
#include "map.h"

void engine_prompt(const char *msg);

#define BLK_DIRECTORY   BLK_DISK_DIR      /* (not the actor canvases: they */
#define BLK_SCRATCH     BLK_DISK_SCRATCH  /*  fill BLK_ACTOR_WORK)         */
#define MOTOR_OFF_TICKS 120

#define SAVE_DISK       0xFF
#define SLOT_SECTORS    96
#define SAVE_SLOTS      14                /* (1440 - 1) / 96 */
#define SAVE_MAX        ((SLOT_SECTORS - 1) * 256u)
#define STAGE_BYTES     ((uint16_t)BLK_FREE_COUNT * 0x2000u)
#define DATA_BLOCK_ADDR 0xE000u

static uint16_t pending_entry;
static uint8_t  motor_ticks;

void diskio_init(void)
{
}

uint8_t diskio_load_index(void)
{
  if (gamedisk_open(BLK_DIRECTORY) != GAMEDISK_OK) {
    return 0;
  }
  lang = LANG_EN;
  return 1;
}

void diskio_load_game_objects(void)
{
  gamedisk_entry_t e;
  uint8_t saved = mmu_current(SLOT_DATA0);
  uint8_t *src;
  uint16_t i, n;
  if (gamedisk_load(0, BLK_SCRATCH, 0) != GAMEDISK_OK) {
    fatal_error(ERR_INDEX_LOAD_FAILED);
  }
  motor_ticks = 0;
  gamedisk_entry(0, &e);
  n = e.length < NUM_GAME_OBJECTS ? e.length : NUM_GAME_OBJECTS;
  mmu_map(SLOT_DATA0, BLK_SCRATCH);
  src = (uint8_t *)DATA_WINDOW_ADDR;
  for (i = 0; i < n; ++i) {
    vm_state.global_game_objects[i] = src[i];
  }
  mmu_map(SLOT_DATA0, saved);
}

uint16_t diskio_start_resource_loading(uint8_t type, uint8_t id)
{
  gamedisk_entry_t e;
  switch (type) {
    case RES_TYPE_ROOM:
      pending_entry = id;
      break;
    case RES_TYPE_COSTUME:
      pending_entry = GAMEDISK_COSTUME(id);
      break;
    case RES_TYPE_SCRIPT:
      pending_entry = GAMEDISK_SCRIPT(id);
      break;
    default:
      return 0;               /* sounds come from the sound banks */
  }
  gamedisk_entry(pending_entry, &e);
  if (!e.disk) {
    fatal_error(ERR_RESOURCE_NOT_FOUND);
  }
  return e.length;
}

void diskio_continue_resource_loading_page(uint8_t page)
{
  uint8_t r = gamedisk_load(pending_entry, (uint8_t)(BLK_HEAP_FIRST + (page >> 5)),
                            (uint16_t)(page & 0x1F) << 8);
  motor_ticks = 0;
  if (r == GAMEDISK_BAD_SUM) {
    fatal_error(ERR_SECTOR_DATA_CORRUPT);
  }
  if (r != GAMEDISK_OK) {
    fatal_error(ERR_READ_TRACK_FAILED);
  }
}

void diskio_continue_resource_loading(uint8_t __huge *target_ptr)
{
  /* Only called with NULL (pre-caching): there is no disk cache here. */
  (void)target_ptr;
}

void diskio_check_motor_off(uint8_t elapsed_jiffies)
{
  if (motor_ticks < MOTOR_OFF_TICKS) {
    motor_ticks += elapsed_jiffies;
    if (motor_ticks >= MOTOR_OFF_TICKS) {
      fdc_motor_off();
    }
  }
}

/* ---- saved games ---------------------------------------------------- */

static uint8_t  sbuf[256];          /* in the data block, always mapped */
static uint16_t s_pos;              /* bytes of the stream so far */
static uint16_t s_len;              /* reading: its length */
static uint8_t  s_slot;
static uint8_t  s_error;

static uint16_t sbuf_offset(void)
{
  return (uint16_t)sbuf - DATA_BLOCK_ADDR;
}

/* raw sector index on the save disk -> track, side, sector */
static uint8_t save_io(uint16_t index, uint8_t block, uint16_t offset, uint8_t write)
{
  uint8_t track = (uint8_t)(index / 36);
  uint8_t side = (uint8_t)((index / 18) & 1);
  uint8_t sector = (uint8_t)(index % 18 + 1);
  motor_ticks = 0;
  if (write) {
    return fdc_write(track, side, sector, block, offset);
  }
  return fdc_read(track, side, sector, block, offset);
}

static uint8_t read_sbuf(uint16_t index)
{
  return save_io(index, BLK_ENGINE_DATA, sbuf_offset(), 0);
}

static uint8_t is_save_disk(void)
{
  if (read_sbuf(0)) {
    return 0;
  }
  return sbuf[0] == 'S' && sbuf[1] == 'P' && sbuf[2] == 'U' && sbuf[3] == 'T' &&
         sbuf[4] == 'M' && sbuf[6] == gamedisk_game && sbuf[7] == SAVE_DISK;
}

/* Make sure the save disk is in the drive; the next resource load asks for
 * the game disk again. */
static void need_save_disk(void)
{
  if (gamedisk_current == SAVE_DISK) {
    return;                             /* checked, and no game disk asked for since */
  }
  gamedisk_current = SAVE_DISK;
  while (!is_save_disk()) {
    fdc_motor_off();
    gamedisk_wanted = SAVE_DISK;        /* (for test scripts, as for game disks) */
    engine_prompt("Insert the save disk and press ENTER");
  }
  gamedisk_wanted = 0;
}

static uint8_t slot_of(const char *filename)
{
  uint8_t n = 0;
  while (filename[n]) {
    ++n;
  }
  n = n ? (uint8_t)(filename[n - 1] - '0') : 0;
  return n < SAVE_SLOTS ? n : 0;
}

static uint16_t slot_base(uint8_t slot)
{
  return 1 + (uint16_t)slot * SLOT_SECTORS;
}

uint8_t diskio_is_real_drive(void) { return 1; }
void diskio_switch_to_real_drive(void) {}

void diskio_insert_savegames_image(void)
{
  need_save_disk();
}

uint8_t diskio_file_exists(const char *filename)
{
  need_save_disk();
  if (read_sbuf(slot_base(slot_of(filename)))) {
    return 0;
  }
  return sbuf[0] == 'S' && sbuf[1] == 'A' && sbuf[2] == 'V' && sbuf[3] == 'E';
}

void diskio_load_file(uint8_t disk_num, const char *filename, uint8_t __far *address)
{
  (void)disk_num; (void)filename; (void)address;
}

void diskio_open_for_reading(const char *filename, uint8_t file_type)
{
  (void)file_type;
  need_save_disk();
  s_slot = slot_of(filename);
  s_pos = 0;
  s_len = 0;
  if (!read_sbuf(slot_base(s_slot)) && sbuf[0] == 'S' && sbuf[1] == 'A') {
    s_len = ((uint16_t)sbuf[4] << 8) | sbuf[5];
  }
}

void diskio_read(uint8_t *target_ptr, uint16_t size)
{
  while (size) {
    uint8_t at = (uint8_t)s_pos;
    uint16_t n = 256 - at;
    if (at == 0 || s_pos == 0) {
      if (s_pos >= s_len || read_sbuf(slot_base(s_slot) + 1 + (s_pos >> 8))) {
        memset(sbuf, 0, sizeof sbuf);        /* past the end: zeros */
      }
    }
    if (n > size) {
      n = size;
    }
    memcpy(target_ptr, sbuf + at, n);
    target_ptr += n;
    size -= n;
    s_pos += n;
  }
}

void diskio_close_for_reading(void)
{
  fdc_motor_off();
}

void diskio_open_for_writing(void)
{
  s_pos = 0;
  s_error = 0;
}

/* Put sbuf's first n bytes into the stage at stream offset `pos`. */
static void stage_put(uint16_t pos, uint16_t n)
{
  uint8_t saved[MAP_DS_SAVE_SIZE];
  map_save_ds(saved);
  mmu_map(SLOT_DATA0, (uint8_t)(BLK_FREE_FIRST + (pos >> 13)));
  mmu_map(SLOT_DATA1, (uint8_t)(BLK_FREE_FIRST + (pos >> 13) + 1));
  memcpy((uint8_t *)DATA_WINDOW_ADDR + (pos & 0x1FFF), sbuf, n);
  map_restore_ds(saved);
}

void diskio_write(const uint8_t __huge *data, uint16_t size)
{
  while (size) {
    uint16_t n = size > sizeof sbuf ? sizeof sbuf : size;
    if (s_pos + n > SAVE_MAX || s_pos + n > STAGE_BYTES) {
      s_error = 1;                         /* too big for a slot */
      return;
    }
    memcpy(sbuf, (const uint8_t *)data, n);   /* with the caller's mapping */
    stage_put(s_pos, n);
    data += n;
    size -= n;
    s_pos += n;
  }
}

void diskio_close_for_writing(const char *filename, uint8_t file_type)
{
  uint16_t base, i, sectors;
  (void)file_type;
  need_save_disk();
  base = slot_base(slot_of(filename));
  sectors = (s_pos + 255) >> 8;
  for (i = 0; i < sectors && !s_error; ++i) {
    uint16_t off = i << 8;
    if (save_io(base + 1 + i, (uint8_t)(BLK_FREE_FIRST + (off >> 13)), off & 0x1FFF, 1)) {
      s_error = 1;
    }
  }
  if (!s_error) {                          /* the header last: a slot is only */
    memset(sbuf, 0, sizeof sbuf);          /* valid once its data is there   */
    sbuf[0] = 'S'; sbuf[1] = 'A'; sbuf[2] = 'V'; sbuf[3] = 'E';
    sbuf[4] = (uint8_t)(s_pos >> 8);
    sbuf[5] = (uint8_t)s_pos;
    if (save_io(base, BLK_ENGINE_DATA, sbuf_offset(), 1)) {
      s_error = 1;
    }
  }
  fdc_motor_off();
  if (s_error) {
    engine_prompt(fdc_last & 0x40 ? "Save disk is write-protected. ENTER"
                                  : "Could not save the game. ENTER");
  }
}
