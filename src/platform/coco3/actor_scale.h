/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Classic costume scaling, adapted from ScummVM (COPYRIGHT.SCUMMVM).
 * GPL-3.0-or-later. v3 builds only. */
#ifndef SPUTM_ACTOR_SCALE_H
#define SPUTM_ACTOR_SCALE_H
#include <stdint.h>
typedef struct {
  int16_t x, y;
  uint16_t width, height;
  uint8_t phase_x, phase_y;
} actor_scale_layout_t;
uint16_t actor_scale_count(uint8_t phase, int8_t step, uint16_t n, uint8_t scale);
void actor_scale_layout(int16_t x, int16_t y, uint16_t width, uint16_t height,
    uint8_t mirror, uint8_t sx, uint8_t sy, actor_scale_layout_t *out);
void actor_scaled_cel(uint16_t canvas, uint8_t canvas_h, uint8_t canvas_w,
    int16_t x, uint8_t y, const uint8_t *cel, uint8_t mirror,
    const uint8_t *remap, uint8_t sx, uint8_t sy, uint8_t px, uint8_t py);
#endif
