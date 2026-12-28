/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Read already XOR-decoded LFL bytes from consecutive CoCo physical blocks.
 * Destination must be in always-mapped RAM outside $8000-$9fff; it must not
 * overlap source physical blocks. Slot 4 is restored, including on failure.
 * Source offset is relative to block and must be below $2000. No bank beyond
 * $3f is accessed. Not reentrant; IRQ/FIRQ handlers must preserve slot 4.
 */
#ifndef SPUTM_V3_LFL_BANKED_H
#define SPUTM_V3_LFL_BANKED_H
#include <stdint.h>
uint8_t v3_lfl_copy(uint8_t block, uint16_t offset, uint8_t *dst, uint16_t len);
/* XOR-decode in place once after a verified disk load, before caching.
 * Restores slot 4; resource blocks must be writable and not overlap code. */
#endif
