/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SPUTM_V3_WINDOW_JOB_H
#define SPUTM_V3_WINDOW_JOB_H
#include "v3_lfl_room.h"
/* One caller-owned prefetch job. Do not expose or reuse slot until step
 * returns 2. Source room and all buffers must remain pinned until completion.
 * This is isolated from the current renderer's incompatible memory map. */
typedef struct { v3_lfl_strip_job strip; uint8_t slot, state; } v3_window_job;
uint8_t v3_window_begin(v3_window_job *job, uint8_t block, uint16_t offset,
                        uint16_t len, uint16_t strip, uint8_t slot,
                        uint8_t *scratch, uint16_t capacity,
                        uint8_t *image, uint8_t *mask);
/* 0 failure, 1 pending, 2 ready. budget limits image pixels, not the
 * preparation, final mask decode, or full strip commit. */
uint8_t v3_window_step(v3_window_job *job, uint16_t budget);
#endif
