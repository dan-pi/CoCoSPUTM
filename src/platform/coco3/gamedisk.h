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
  uint8_t disk;                 /* 0: no such room */
  uint16_t sector;              /* first raw sector on that disk */
  uint8_t length_hi;
  uint16_t length;              /* length = length_hi * 65536 + length */
  uint16_t checksum;
} gamedisk_entry_t;

extern uint8_t gamedisk_game;          /* 'Z' or 'M' */
extern uint8_t gamedisk_count;         /* disks in the set */
extern uint8_t gamedisk_current;       /* disk now in the drive, 0 unknown */
extern uint8_t gamedisk_wanted;        /* disk being asked for, 0 none */

/* Called while gamedisk_wanted is set, until the player says the disk is
 * in (return 1 to check again). */
extern uint8_t (*gamedisk_swap_hook)(uint8_t disk);

/* Read the boot disk's label and directory (uses scratch_block). */
uint8_t gamedisk_open(uint8_t scratch_block);

/* Directory entry for a room. */
void gamedisk_entry(uint8_t room, gamedisk_entry_t *e);

/* Load a room into consecutive blocks from first_block, asking for its disk
 * if needed, and check its checksum. */
uint8_t gamedisk_load_room(uint8_t room, uint8_t first_block);

#endif
