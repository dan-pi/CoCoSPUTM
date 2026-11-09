/* SPUTM-CoCo - the engine's disk calls (src/diskio.h) on the CoCo 3
 *
 * MEGASPUTM reads its LFL files from D81 images through the MEGA65's
 * floppy controller. Here every resource is a directory entry on the
 * game's own disks (gamedisk.c, format 2), read straight into the resource
 * heap. Disk swaps are asked for through gamedisk_swap_hook.
 *
 * Saving and loading games come with M7; until then the save calls do
 * nothing and "no save game" is reported.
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

#define BLK_DIRECTORY   BLK_DISK_DIR      /* (not the actor canvases: they */
#define BLK_SCRATCH     BLK_DISK_SCRATCH  /*  fill BLK_ACTOR_WORK)         */
#define MOTOR_OFF_TICKS 120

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

/* ---- save games: M7 ------------------------------------------------- */

uint8_t diskio_is_real_drive(void) { return 1; }
void diskio_switch_to_real_drive(void) {}
void diskio_insert_savegames_image(void) {}
uint8_t diskio_file_exists(const char *filename) { (void)filename; return 0; }
void diskio_load_file(uint8_t disk_num, const char *filename, uint8_t __far *address)
{
  (void)disk_num; (void)filename; (void)address;
}
void diskio_open_for_reading(const char *filename, uint8_t file_type)
{
  (void)filename; (void)file_type;
}
void diskio_read(uint8_t *target_ptr, uint16_t size) { (void)target_ptr; (void)size; }
void diskio_close_for_reading(void) {}
void diskio_open_for_writing(void) {}
void diskio_write(const uint8_t __huge *data, uint16_t size) { (void)data; (void)size; }
void diskio_close_for_writing(const char *filename, uint8_t file_type)
{
  (void)filename; (void)file_type;
}
