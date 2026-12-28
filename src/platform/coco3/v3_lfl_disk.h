/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SPUTM_V3_LFL_DISK_H
#define SPUTM_V3_LFL_DISK_H
#include <stdint.h>
/* Prototype directory entry for one intact LFL in contiguous raw sectors.
 * Sector is in the existing gamedisk raw-sector numbering. The directory lives in a physical block; callbacks must remain callable in their code bank. This is not a Disk BASIC FAT
 * reader; a disk builder must place the unchanged files and provide entries. */
typedef struct { uint8_t disk; uint16_t first_sector; uint32_t length; } v3_lfl_extent;
typedef struct { uint8_t directory_block; uint16_t directory_offset, count; uint8_t sector_disk, sector_valid, sector_count; uint16_t sector_number; } v3_lfl_disk;
/* Load boot directory entry 0 into the unused upper part of block $38.
 * Requires gamedisk_open first; existing entry table must fit below $0f00.
 * This initialises only LFL extents, not the 00.LFL game index. */
uint8_t v3_lfl_disk_open(v3_lfl_disk *disk);
/* Match v3_lfl_locate's callbacks: reads return XOR-decoded bytes. Destination
 * must be outside MMU slot 4. Reads ahead into block $3A: sectors [sector_number, +sector_count) of sector_disk.
 * (A run to the end of the track when the reads are going on in order and no
 * music plays: a track a revolution, not a sector every few slots.) */
uint8_t v3_lfl_disk_read(void *context, uint8_t file, uint32_t at,
                          uint8_t *dst, uint16_t count);
uint8_t v3_lfl_disk_copy(v3_lfl_disk *disk, uint8_t file, uint32_t at,
                         uint8_t block, uint16_t offset, uint16_t count);
/* (v4) 1: a room is about to be read; 0: it has been */
void v3_lfl_disk_more(uint8_t on);
uint8_t v3_lfl_disk_length(void *context, uint8_t file, uint32_t *length);
#endif
