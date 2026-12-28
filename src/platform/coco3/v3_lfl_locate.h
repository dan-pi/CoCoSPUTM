/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SPUTM_V3_LFL_LOCATE_H
#define SPUTM_V3_LFL_LOCATE_H
#include "v3_lfl_index.h"
/* Callbacks access whole original LFL files, without assuming filesystem or
 * sector layout. read returns decoded (XOR removed) bytes; it must write
 * exactly count bytes or return 0. length returns file size, or 0 if absent.
 * Callbacks must remain callable in the current code bank. */
typedef uint8_t (*v3_lfl_read_fn)(void *context, uint8_t file, uint32_t at,
                                   uint8_t *dst, uint16_t count);
typedef uint8_t (*v3_lfl_length_fn)(void *context, uint8_t file, uint32_t *length);
typedef struct { uint8_t file; uint16_t offset, length; } v3_lfl_location;
/* Validate an already resolved file/offset against resource boundaries. */
uint8_t v3_lfl_locate_offset(uint8_t file, uint16_t target, void *context,
                             v3_lfl_read_fn read, v3_lfl_length_fn length,
                             v3_lfl_location *result);
/* Validates that the requested offset starts a real sequential resource,
 * rather than a stray index offset. No resource data is copied. */
uint8_t v3_lfl_locate(const uint8_t *index, uint16_t index_len,
                      uint8_t kind, uint8_t id, void *context,
                      v3_lfl_read_fn read, v3_lfl_length_fn length,
                      v3_lfl_location *result);
#endif
