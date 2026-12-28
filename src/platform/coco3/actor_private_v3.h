/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SPUTM_ACTOR_PRIVATE_V3_H
#define SPUTM_ACTOR_PRIVATE_V3_H
#include "actor.h"
typedef struct {
  int16_t next_x, next_y, dx, dy;
  uint16_t step_x, threshold, xfrac, yfrac, xadd, yadd;
  int16_t second_x, second_y;
  uint8_t exact_next, has_second, gate_box;
} walk_v3_t;

extern uint8_t cel_arrays_cur_actor;
extern uint8_t *cel_level_animation, *cel_level_first_cmd_offs, *cel_level_num_cmd_offs;
extern uint16_t *cel_level_cmd_offs;
extern uint16_t cel_stopped[MAX_LOCAL_ACTORS], cel_anim_counter[MAX_LOCAL_ACTORS];
extern uint16_t level_pos_x[CEL_LEVELS];
extern int16_t level_pos_y[CEL_LEVELS];
extern uint8_t level_phase_x[CEL_LEVELS], level_phase_y[CEL_LEVELS];
extern struct costume_cel *cel_data[CEL_LEVELS];
extern walk_v3_t walk_v3[MAX_LOCAL_ACTORS];
extern uint8_t cached_order[MAX_LOCAL_ACTORS], cached_count;
extern int16_t cached_y[MAX_LOCAL_ACTORS];
void actor_state_copy(uint8_t *to, const uint8_t *from, uint8_t n);
void actor_state_fixup(uint8_t kept);
uint8_t *actor_state_at(uint8_t which);
#endif
