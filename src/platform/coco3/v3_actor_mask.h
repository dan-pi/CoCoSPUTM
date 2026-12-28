/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SPUTM_V3_ACTOR_MASK_H
#define SPUTM_V3_ACTOR_MASK_H
#include <stdint.h>
/* Prototype layout: visible mask $2c, actor canvases $2d-$2e.
 * Canvas is column-major, one byte per pixel. sx/sy are relative to the
 * visible room viewport. Clears covered pixels; clips to 320x200.
 * Slots 4-6 are restored. Current renderer/cache map is incompatible. */
uint8_t v3_actor_mask(uint16_t canvas_offset, uint8_t width, uint8_t height,
                      int16_t sx, int16_t sy
#ifdef V4_PLANE2
                      , uint8_t plane2 /* 0: plane 1; else the view's first composite strip + 1 */
#endif
                      );
#endif
