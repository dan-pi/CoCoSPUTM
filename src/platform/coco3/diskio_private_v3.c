/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Cache/motor state private to v3 bank 6. */
#include <stdint.h>
#include "memmap.h"
uint16_t pending_entry;
uint8_t  motor_ticks;
#ifndef SCUMM_V4                    /* (the resource cache) */
uint8_t  x_checked;
uint16_t c_entry[CACHE_SLOTS];      /* directory entry + 1, 0 = free */
uint16_t c_page[CACHE_SLOTS];
uint8_t  c_pages[CACHE_SLOTS];
uint8_t  c_next_slot;
uint16_t c_head;                    /* next free page of the ring */
#endif

#include "v3_lfl_disk.h"
#include "v3_lfl_locate.h"
/* native_lfl_disk is in v3_shared.asm: banks 2 and 3 are handed its address,
 * so it can't live in this one */
typedef char v3_lfl_disk_size_check[sizeof(v3_lfl_disk) == 10 ? 1 : -1];
v3_lfl_location native_pending;
uint16_t native_tables_size;
uint8_t native_pending_kind;
