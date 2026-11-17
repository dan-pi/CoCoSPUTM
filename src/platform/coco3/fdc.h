/* SPUTM-CoCo - floppy sector reads without Disk BASIC (fdc_asm.asm)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef SPUTM_FDC_H
#define SPUTM_FDC_H

#include "stdint.h"

/* Install the NMI handler and step drive 0 to track 0. */
void fdc_init(void);

/* Read one 256-byte sector (side 0/1, sector 1-18) into physical memory
 * block `block` at `offset`. Returns 0, or the controller's error bits
 * after five tries. Interrupts are masked while it reads. */
uint8_t fdc_read(uint8_t track, uint8_t side, uint8_t sector, uint8_t block, uint16_t offset);

/* Read `count` consecutive sectors of one track (starting at `sector`)
 * into memory from block:offset onward, each starting as soon as the last
 * ends, so a track comes in within a revolution or two. A block is filled
 * to its end before moving to the next. */
uint8_t fdc_read_run(uint8_t track, uint8_t side, uint8_t sector, uint8_t count,
                     uint8_t block, uint16_t offset);

void fdc_motor_off(void);

/* The drive (0 or 1) reads and writes use from now on, and whether the
 * selected one has a disk turning (check before reading a drive that may
 * not be there: such a read would never end). */
void fdc_select(uint8_t drive);
uint8_t fdc_ready(void);
extern uint8_t fdc_drive;

extern uint8_t fdc_last;      /* the controller status after the last command */

/* Write one 256-byte sector from physical memory block:offset. 0 = ok,
 * else the controller status ($40 = write-protected). */
uint8_t fdc_write(uint8_t track, uint8_t side, uint8_t sector, uint8_t block, uint16_t offset);

/* Sum of the first `length` bytes (up to 8192) of a block, modulo 65536. */
uint16_t mem_sum(uint8_t block, uint16_t offset, uint16_t length);

#endif
