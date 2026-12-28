/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef WALK_NEAR_V3_H
#define WALK_NEAR_V3_H
/* An answer of walkbox_correct_pixels (walk_box_data_v3.c) */
#define WALK_NEAR 4                     /* (a power of 2) */
typedef struct { uint8_t actor, box; walk_point_v3_t from, to; } walk_near_t;
extern walk_near_t walk_near[WALK_NEAR];   /* actor 0xFF: none */
extern uint8_t walk_near_next;
#endif
