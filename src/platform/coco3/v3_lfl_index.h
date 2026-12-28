/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SPUTM_V3_LFL_INDEX_H
#define SPUTM_V3_LFL_INDEX_H
#include <stdint.h>
#define V3_LFL_ROOM 0
#define V3_LFL_COSTUME 1
#define V3_LFL_SCRIPT 2
#define V3_LFL_SOUND 3
/* Decoded 00.LFL must be contiguous in memory. Result identifies original
 * NN.LFL and byte offset; rooms use file=id, offset=0, independently of the
 * index room field. Missing entries and malformed index return 0. A result
 * must still be verified against the target file and its resource header. */
uint8_t v3_lfl_index_find(const uint8_t *index, uint16_t len, uint8_t kind,
                          uint8_t id, uint8_t *file, uint16_t *offset);
/* Same lookup after separating the object records from 00.LFL: tables
 * begins at the first resource-count byte and contains the four tables. */
uint8_t v3_lfl_tables_find(const uint8_t *tables, uint16_t len, uint8_t kind,
                           uint8_t id, uint8_t *file, uint16_t *offset);
/* Decode a resource's little-endian size from its first four decoded bytes.
 * file_remaining is 32-bit because an original LFL file can exceed 64 KiB. */
uint8_t v3_lfl_resource_size(const uint8_t *header, uint32_t file_remaining,
                             uint16_t *length);
#endif
