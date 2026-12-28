/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SPUTM_V3_ROOM_NORMALIZE_H
#define SPUTM_V3_ROOM_NORMALIZE_H
#include <stdint.h>
/* Convert a decoded original v3 room's fixed metadata to 6809 byte order.
 * Object image data and object code headers remain in original byte order.
 * Input begins at block:offset; slots and interrupt masks are preserved.
 * Returns 0 without writing for an invalid room header. */
uint8_t v3_room_normalize(uint8_t block, uint16_t offset, uint16_t length);
#endif
