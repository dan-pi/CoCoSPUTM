/* SPUTM-CoCo - the game's own disks (layout: tools/coco3/mkgamedisks.py)
 *
 * The boot disk carries a directory of every room: which disk it is on,
 * where, how long, and a checksum. Rooms are read straight into physical
 * memory blocks. When a room is on another disk, gamedisk asks the player
 * for it through gamedisk_swap_hook and checks the disk's label.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef SPUTM_GAMEDISK_H
#define SPUTM_GAMEDISK_H

#include "stdint.h"

#define GAMEDISK_MAX_ROOMS 100

#define GAMEDISK_OK         0
#define GAMEDISK_NOT_BOOT   1   /* the disk in the drive isn't a boot disk */
#define GAMEDISK_NO_ROOM    2
#define GAMEDISK_READ_ERROR 3
#define GAMEDISK_BAD_SUM    4

typedef struct {
  uint8_t disk;                 /* 0: no such resource */
  uint16_t sector;              /* first raw sector on that disk */
  uint16_t length;
  uint16_t checksum;
  uint8_t copies;               /* disks that also hold it (bit 0 = disk 1) */
} gamedisk_entry_t;

/* Directory entry numbers: rooms 0-99 (0 is the index's global object
 * table), then costumes, then scripts. */
#define GAMEDISK_COSTUME(id) ((uint16_t)GAMEDISK_MAX_ROOMS + (id))
#define GAMEDISK_SCRIPT(id)  ((uint16_t)GAMEDISK_MAX_ROOMS + gamedisk_costumes + (id))
#define GAMEDISK_SOUND(id)   ((uint16_t)GAMEDISK_MAX_ROOMS + gamedisk_costumes + \
                              gamedisk_scripts + (id))
/* The C64 versions' sounds, for an xSID (c64data.py blob): the entry after
 * the sounds; disk 0 when the set was made without them. */
#define GAMEDISK_C64_SOUNDS  GAMEDISK_SOUND(gamedisk_sounds)

extern uint8_t gamedisk_game;          /* 'Z' or 'M' */
extern uint8_t gamedisk_count;         /* disks in the set */
extern uint8_t gamedisk_current;       /* disk now in the drive, 0 unknown */

/* Two drives: the one not in use, if it holds disk n (check: or says so),
 * becomes the one in use (1). gamedisk_forget after asking for a swap;
 * gamedisk_note: what the drive in use holds. */
uint8_t gamedisk_other_drive(uint8_t n, uint8_t (*check)(void));
void gamedisk_forget(void);
void gamedisk_note(uint8_t n);
extern uint8_t gamedisk_wanted;        /* disk being asked for, 0 none */
extern uint8_t gamedisk_costumes;      /* costume entries */
extern uint8_t gamedisk_scripts;       /* script entries */
extern uint8_t gamedisk_sounds;        /* sound entries (label byte 15) */
extern uint16_t gamedisk_entries;      /* directory entries */

/* Called while gamedisk_wanted is set, until the player says the disk is
 * in (return 1 to check again). */
extern uint8_t (*gamedisk_swap_hook)(uint8_t disk);

/* Read the boot disk's label and directory (Passport: whichever disk of the
 * set is in the drive, each being a boot disk); the directory stays in
 * directory_block (which the disk code also uses to read labels). */
uint8_t gamedisk_open(uint8_t directory_block);

/* A byte of the label last read (the boot disk's, right after
 * gamedisk_open). */
uint8_t gamedisk_label(uint8_t offset);

/* Directory entry n. */
void gamedisk_entry(uint16_t n, gamedisk_entry_t *e);

/* Load entry n to block:offset (on through the following blocks), asking
 * for its disk if needed, and check its checksum. Leaves the motor on. */
uint8_t gamedisk_load(uint16_t n, uint8_t block, uint16_t offset);

/* Load a room into consecutive blocks from first_block, asking for its disk
 * if needed, and check its checksum. */
uint8_t gamedisk_load_room(uint8_t room, uint8_t first_block);

#ifdef SCUMM_V3
/* Read one raw LFL file sector, asking for disk as needed. */
uint8_t gamedisk_lfl_run(uint8_t disk, uint16_t sector, uint8_t max, uint8_t block, uint16_t offset);
/* Read a complete data-disk track (18 sectors) into a reserved block. */
#endif
#endif
