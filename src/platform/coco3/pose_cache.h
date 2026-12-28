/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* see pose_cache.c */
#ifndef SPUTM_POSE_CACHE_H
#define SPUTM_POSE_CACHE_H
#include "stdint.h"

struct pose_key {
  uint16_t h1, h2;             /* the cels and their places */
  uint8_t  w, h, pal, costume;
};

void pose_flush(void);
uint8_t pose_fetch(const struct pose_key *k, uint16_t canvas_off);
void pose_keep(const struct pose_key *k, uint16_t canvas_off);

#endif
