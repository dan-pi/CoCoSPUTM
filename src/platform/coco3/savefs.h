/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* saved games as files on an RS-DOS disk (savefs.c) */
#ifndef SPUTM_SAVEFS_H
#define SPUTM_SAVEFS_H

#include "stdint.h"

#define SAVE_DISK       0xFF    /* gamedisk_current: the save disk is in */
#define SV_GRANS        11      /* the largest save: 99 sectors */
#define DIR_TRACK       17
#define FAT_SECTOR      2
#define GRANULES        68

#define SV_OK           0
#define SV_ERROR        1
#define SV_FULL         2
#define SV_DIR_FULL     3
#define SV_PROTECTED    4

/* The sector buffer: the far end of the stack's 1.5K, which only the
 * drawing gets near (never past $0400), and no save happens in there. */
extern uint8_t diskio_sbuf[256];   /* (fdc_asm.asm: $0010) */
extern uint8_t  sv_granules;       /* granules of the open file, or free to write */
extern uint16_t sv_length;         /* reading: the file's length, 0 none */
extern uint8_t  sv_dir_sector;     /* the file's (or a free) entry, 0 none */

extern uint8_t  sv_dir_offset;
extern uint8_t  sv_chain[SV_GRANS];
extern uint8_t  sv_name[11];       /* the file's, as in the directory */

/* A sector of the save disk, to or from block:offset; 0 = ok */
uint8_t savefs_io(uint8_t track, uint8_t sector, uint8_t block, uint16_t offset, uint8_t write);
/* to or from diskio_sbuf: SV_ code */
uint8_t savefs_buf_io(uint8_t track, uint8_t sector, uint8_t write);

/* Find slot's file on the save disk, asking for a disk if there is none. */
void savefs_open(uint8_t slot, uint8_t writing);
/* Sector k of the open file, to or from diskio_sbuf: SV_ code. */
uint8_t savefs_sector(uint8_t k, uint8_t write);
/* The data is written: make it the file. */
uint8_t savefs_commit(uint16_t length);
void savefs_message(uint8_t code);

#endif
