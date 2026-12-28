/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 * Derived from MEGASPUTM and ScummVM; see COPYRIGHT for full attributions.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* MEGASPUTM - Graphic Adventure Engine for the MEGA65
 *
 * MEGASPUTM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#pragma once

#include <stdint.h>

struct walk_box {
  uint8_t top_y;
  uint8_t bottom_y;
  uint8_t topleft_x;
  uint8_t topright_x;
  uint8_t bottomleft_x;
  uint8_t bottomright_x;
  uint8_t mask;
  uint8_t classes;
};

enum walk_box_class {
  WALKBOX_CLASS_BOX_PLAYER_ONLY = 0x20,
  WALKBOX_CLASS_BOX_LOCKED      = 0x40,
  WALKBOX_CLASS_BOX_INVISIBLE   = 0x80
};

extern uint8_t          num_walk_boxes;
extern struct walk_box *walk_boxes;
extern uint8_t         *walk_box_matrix;

#ifdef SCUMM_V3
void walkbox_set_classes_v3(uint8_t box, uint8_t flags);
#ifdef SCUMM_V4
uint8_t walkbox_scale_v4(uint8_t box, int16_t y);
#include "v4_room.h"
extern v4_scale_slot walk_scale_slots[V4_SCALE_SLOTS];
#endif
typedef struct { int16_t x, y; } walk_point_v3_t;
void walkbox_load_v3(uint16_t offset, uint16_t image_offset, uint16_t room_size);
uint8_t walkbox_correct_pixels(uint8_t actor, int16_t *x, int16_t *y);
uint8_t walkbox_contains_pixels(uint8_t box, int16_t x, int16_t y);
uint8_t walkbox_gate_pixels(uint8_t from, uint8_t next, uint8_t final,
    int16_t x, int16_t y, int16_t dest_x, int16_t dest_y,
    walk_point_v3_t *p2, walk_point_v3_t *p3);
#else
extern uint8_t          walk_box_classes[16];
#endif

// main functions
uint8_t walkbox_get_next_box(uint8_t cur_box, uint8_t target_box);
uint8_t walkbox_get_box_masking(uint8_t box_id);
uint8_t walkbox_get_box_classes(uint8_t box_id);
uint8_t walkbox_correct_position_to_closest_box(uint8_t actor_id, uint8_t *x, uint8_t *y);
uint16_t walkbox_get_corrected_box_position(struct walk_box *box, uint8_t *x, uint8_t *y);
void walkbox_find_closest_box_point(uint8_t box_id, uint8_t *px, uint8_t *py);

