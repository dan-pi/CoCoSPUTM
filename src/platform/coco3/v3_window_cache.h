/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SPUTM_V3_WINDOW_CACHE_H
#define SPUTM_V3_WINDOW_CACHE_H
#include "v3_window_job.h"
/* A 48-slot direct-mapped strip window. A slot is valid only when its tag
 * matches. A room change must call init; buffers and source stay pinned.
 * This scheduler is not yet called by the engine's renderer. */
typedef struct {
  v3_window_job job;
  uint16_t tags[48], room_strips, view_left, pending;
  uint16_t offset, len, capacity;
  uint8_t block, active;
  uint8_t *scratch, *image, *mask;
} v3_window_cache;
uint8_t v3_cache_init(v3_window_cache *cache, uint8_t block, uint16_t offset,
                      uint16_t len, uint16_t room_strips, uint8_t *scratch,
                      uint16_t capacity, uint8_t *image, uint8_t *mask);
/* Clamp requested left edge; changing it cancels irrelevant in-flight work. */
void v3_cache_view(v3_window_cache *cache, uint16_t left);
/* 0 error, 1 loading, 2 all desired strips ready; one job per call at most.
 * Budget bounds only image decode pixels, not setup, mask, or final copy. */
uint8_t v3_cache_step(v3_window_cache *cache, uint16_t budget);
/* 1 when all visible room strips are ready. */
uint8_t v3_cache_view_ready(const v3_window_cache *cache);
#endif
