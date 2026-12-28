/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* v3: the per-cel-level scratch of the actor being animated. In fixed
 * data, not in bank 2 with the rest (actor_private_v3.c): the bank is full. */
#include "actor_private_v3.h"
uint16_t level_pos_x[CEL_LEVELS];
int16_t level_pos_y[CEL_LEVELS];
uint8_t level_phase_x[CEL_LEVELS], level_phase_y[CEL_LEVELS];
struct costume_cel *cel_data[CEL_LEVELS];
uint16_t cel_stopped[MAX_LOCAL_ACTORS], cel_anim_counter[MAX_LOCAL_ACTORS];
