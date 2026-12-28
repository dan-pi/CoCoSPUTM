/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SPUTM_V3_LFL_INDEX_LOAD_H
#define SPUTM_V3_LFL_INDEX_LOAD_H
#include "v3_lfl_locate.h"
/* The sink stores object records and index tables separately. It must not
 * retain scratch, and no data is valid until this routine succeeds. */
#define V3_INDEX_OBJECTS 0
#define V3_INDEX_TABLES 1
typedef uint8_t (*v3_lfl_index_sink_fn)(void *context, uint8_t section,
                                       uint16_t offset, const uint8_t *data,
                                       uint16_t count);
/* Loads decoded 00.LFL in chunks. max_objects and max_tables enforce target
 * memory reservations. Scratch is caller-owned and must be always mapped. */
uint8_t v3_lfl_index_load(void *source_context, v3_lfl_read_fn read,
                          v3_lfl_length_fn length, void *sink_context,
                          v3_lfl_index_sink_fn sink, uint8_t *scratch,
                          uint16_t scratch_size, uint16_t max_objects,
                          uint16_t max_tables, uint16_t *objects,
                          uint16_t *tables_size);
/* CoCo sink: reserves $3e object table and $38:$1700-$1eff index tables.
 * Source data must remain outside slot 4; slot 4 is restored after writing. */
uint8_t v3_lfl_index_sink(void *context, uint8_t section, uint16_t offset,
                          const uint8_t *data, uint16_t count);
#endif
