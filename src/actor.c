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

#include "actor.h"
#ifdef C64_ACTORS
#include "c64_costume.h"
#endif
#include "costume.h"
#ifdef SCUMM_V3
extern uint8_t actor_remap[16][16];     /* gfx_low.asm */
#endif
#include "error.h"
#include "gfx.h"
#include "map.h"
#include "memory.h"
#include "resource.h"
#include "util.h"
#include "vm.h"
#include "walk_box.h"
#ifdef POSE_CACHE
void gfx_pose_costume(uint8_t costume);
#endif
#ifdef SCUMM_V3
#include "actor_scale.h"
#include "objects_v3.h"
#endif
#include <stdint.h>
#include <stdlib.h>
#include <string.h>


#ifdef SCUMM_V3
#include "actor_private_v3.h"
#else
uint8_t __zpage cel_arrays_cur_actor;
uint8_t * __attribute__((zpage)) cel_level_animation;
uint16_t * __attribute__((zpage)) cel_level_cmd_offs;
uint8_t * __attribute__((zpage)) cel_level_first_cmd_offs;
uint8_t * __attribute__((zpage)) cel_level_num_cmd_offs;
static uint16_t cel_stopped[MAX_LOCAL_ACTORS];
static uint16_t cel_anim_counter[MAX_LOCAL_ACTORS];

#endif


actors_t actors;
local_actors_t local_actors;

#ifndef SCUMM_V3
static uint16_t            level_pos_x[CEL_LEVELS];
#ifdef SCUMM_V3
static int16_t             level_pos_y[CEL_LEVELS];
static uint8_t             level_phase_x[CEL_LEVELS], level_phase_y[CEL_LEVELS];
#else
static uint8_t             level_pos_y[CEL_LEVELS];
#endif
static struct costume_cel *cel_data[CEL_LEVELS];

#endif

// private functions
static uint8_t get_free_local_id(void);
static void activate_costume(uint8_t actor_id);
static void deactivate_costume(uint8_t actor_id);
static void start_walking(uint8_t local_id);
static void do_step(uint8_t actor_id, uint8_t local_id);
static uint8_t is_walk_to_done(uint8_t actor_id, uint8_t local_id);
static uint8_t is_next_walk_to_point_reached(uint8_t actor_id, uint8_t local_id);
static uint8_t is_point_reached(uint8_t local_id, uint8_t x, uint8_t y);
static void stop_walking(uint8_t local_id);
#ifndef SCUMM_V3
static void calculate_next_box_point(uint8_t local_id);
#endif
static void calculate_step(uint8_t local_id);
static void add_local_actor(uint8_t actor_id);
static void remove_local_actor(uint8_t actor_id);
static void reset_animation(uint8_t local_id);
static void update_walk_direction(uint8_t local_id);
static uint8_t correct_direction(uint8_t local_id, uint8_t dir);
static uint8_t turn_to_direction(uint8_t local_id, uint8_t target_dir);
static void turn(uint8_t local_id);
static void set_cel_arrays(uint8_t local_id);
#ifdef SCUMM_V3
static void decode_animation_v3(uint8_t local_id, uint16_t animation);
static uint8_t only_level = 0xff;       /* the one limb it is for (0xff: all) */
static uint8_t actor_position_box_v3(uint8_t actor_id, uint8_t *x, uint8_t *y);
static uint8_t actor_box_mask_v3(uint8_t actor_id, uint8_t box);
static void calculate_step_v3(uint8_t local_id);
static void do_step_v3(uint8_t actor_id, uint8_t local_id);
/* Result of selecting a candidate leg in the shared walking scheduler. */
/* the direction of the leg being walked, before correct_direction (v2's step
 * counter, which v3 has no use for, so the saved games' layout stays) */
#define RAW_WALK_DIR(local_id) local_actors.walk_diff[local_id]
enum walk_leg_result { WALK_LEG_STOP, WALK_LEG_READY, WALK_LEG_RETRY, WALK_LEG_ADVANCE };
static uint8_t choose_leg_v3(uint8_t local_id, uint8_t *advance_box);
#endif

//-----------------------------------------------------------------------------------------------

/**
  * @defgroup actor_init Actor Init Functions
  * @{
  */

void actor_init(void)
{
  for (uint8_t i = 0; i < NUM_ACTORS; ++i) {
    actors.local_id[i] = 0xff;
#ifdef SCUMM_V3
    actor_defaults_v3(i);
#endif
    if (i < MAX_LOCAL_ACTORS) {
      local_actors.global_id[i] = 0xff;
    }
  }
  cel_arrays_cur_actor = 0xff;
}

#ifdef SCUMM_V3
/* initActor(0) retains room, position, costume and facing. */
void actor_defaults_v3(uint8_t actor_id)
{
  actor_v3_t *a = &actors.v3[actor_id];
  a->speed_x = 8;
  a->speed_y = 2;
  a->init_frame = 1;
  a->walk_frame = 2;
  a->stand_frame = 3;
  a->talk_start = 4;
  a->talk_stop = 5;
  a->width = 24;
  a->scale_x = a->scale_y = 255;
  a->ignore_boxes = 0;
  a->anim_speed = 0;
  a->last_box_x = a->last_box_y = 0;
  actors.elevation[actor_id] = 0;
  a->elevation = 0;
  actors.talk_color[actor_id] = 15;
  actors.sound[actor_id] = 0;
  if (actors.local_id[actor_id] != 0xff) {
    local_actors.walking[actors.local_id[actor_id]] = WALKING_STATE_STOPPED;
  }
}

/* ScummVM o5_actorOps SO_IGNORE_BOXES calls putActor for a visible
 * actor. Repositioning clears the walk and establishes an invalid box,
 * rather than leaving the previous box's clipping/direction active. */
void actor_ignore_boxes_v3(uint8_t actor_id)
{
  actors.v3[actor_id].ignore_boxes = 1;
  actor_place_pixels_v3(actor_id, actors.v3[actor_id].x, actors.v3[actor_id].y);
}

/* Scripts, placement and navigation use pixel coordinates. Only the
 * compatibility view of actor positions remains in v2 display units. */
void actor_place_pixels_v3(uint8_t actor_id, int16_t x, int16_t y)
{
  actor_v3_t *a = &actors.v3[actor_id];
  uint8_t local_id = actors.local_id[actor_id];
  if (local_id != 0xff) {
    uint8_t box = walkbox_correct_pixels(actor_id, &x, &y);
    a->y = y;                          /* (his size goes by it, below) */
    local_actors.cur_box[local_id] = box;
    local_actors.next_box[local_id] = box;
    local_actors.walk_to_box[local_id] = box;
    local_actors.walking[local_id] = WALKING_STATE_STOPPED;
    RAW_WALK_DIR(local_id) = actors.dir[actor_id];     /* (not its last leg's) */
    local_actors.walk_to_x[local_id] = local_actors.next_x[local_id] = (uint8_t)(x >> 3);
    local_actors.walk_to_y[local_id] = local_actors.next_y[local_id] = (uint8_t)(y >> 1);
    local_actors.masking[local_id] = actor_box_mask_v3(actor_id, box);
    walk_v3[local_id].has_second = 0;
    walk_v3[local_id].exact_next = 0;
    update_walk_direction(local_id);
    actors.dir[actor_id] = local_actors.walk_dir[local_id];
    vm_update_actors();
  }
  a->x = a->dest_x = x;
  a->y = a->dest_y = y;
  actors.x[actor_id] = (uint8_t)(x >> 3);
  actors.y[actor_id] = (uint8_t)(y >> 1);
}

void actor_walk_pixels_v3(uint8_t actor_id, int16_t x, int16_t y, uint8_t dir)
{
  actor_v3_t *a = &actors.v3[actor_id];
  uint8_t local_id = actors.local_id[actor_id], box;
  if (local_id == 0xff) {
    a->x = a->dest_x = x; a->y = a->dest_y = y;
    actors.x[actor_id] = (uint8_t)(x >> 3);
    actors.y[actor_id] = (uint8_t)(y >> 1);
    if (dir != 255) actors.dir[actor_id] = dir;
    return;
  }
  if (a->ignore_boxes) {
    box = 255;
    local_actors.cur_box[local_id] = 255;
  }
  else {
    box = local_actors.walk_to_box[local_id];
    if (!walkbox_contains_pixels(box, x, y)) box = walkbox_correct_pixels(actor_id, &x, &y);
    if (local_actors.cur_box[local_id] == 255) actor_place_pixels_v3(actor_id, a->x, a->y);
    if (local_actors.walking[local_id] != WALKING_STATE_STOPPED && a->dest_x == x &&
        a->dest_y == y && local_actors.target_dir[local_id] == dir) return;
  }
  if (a->x == x && a->y == y) {
    /* There, but perhaps on the way past, to where the player clicked:
     * ScummVM lets him go on, and Monkey Island's catacombs then hold him for
     * good (room 39's script 202 takes where he stops for its edge). */
    if (dir == 255) dir = actors.dir[actor_id];
    if (dir != actors.dir[actor_id] || (local_actors.walking[local_id] & WALKING_STATE_RESTART) ||
        (local_actors.walking[local_id] & 0x0F) == WALKING_STATE_CONTINUE) {
      actor_stop_and_turn(actor_id, dir);
    }
    return;
  }
  a->dest_x = x; a->dest_y = y;
  local_actors.walk_to_box[local_id] = box;
  local_actors.walk_to_x[local_id] = (uint8_t)(x >> 3);
  local_actors.walk_to_y[local_id] = (uint8_t)(y >> 1);
  local_actors.target_dir[local_id] = dir;
  walk_v3[local_id].has_second = 0;
  local_actors.walking[local_id] |= WALKING_STATE_RESTART;
}

void actor_speed_v3(uint8_t actor_id, uint8_t x, uint8_t y)
{
  uint8_t local_id = actors.local_id[actor_id], state;
  actor_v3_t *a = &actors.v3[actor_id];
  if (a->speed_x == x && a->speed_y == y) return;
  a->speed_x = x;
  a->speed_y = y;
  if (local_id == 0xff) return;
  /* (turning towards the next point too: its step was made for the old speed,
   * and would pass the point by) */
  state = local_actors.walking[local_id] & 0x0F;
  if (state == WALKING_STATE_CONTINUE || state == WALKING_STATE_TURNING) calculate_step_v3(local_id);
}

static uint8_t actor_position_box_v3(uint8_t actor_id, uint8_t *x, uint8_t *y)
{
  if (actors.v3[actor_id].ignore_boxes) return 0xff;
  return walkbox_correct_position_to_closest_box(actor_id, x, y);
}

#ifdef SCUMM_V4
/* ScummVM Actor::setupActorScale: the box's scale at the actor's y */
static void actor_box_scale_v4(uint8_t actor_id, uint8_t box)
{
  actor_v3_t *a = &actors.v3[actor_id];
  if (a->ignore_boxes || box == 0xff) return;
  a->scale_x = a->scale_y = walkbox_scale_v4(box, a->y);
}
#endif

static uint8_t actor_box_mask_v3(uint8_t actor_id, uint8_t box)
{
  if (actors.v3[actor_id].ignore_boxes || box == 0xff) return 0;
#ifdef SCUMM_V4
  actor_box_scale_v4(actor_id, box);
#endif
  return walkbox_get_box_masking(box);
}
#endif

/// @} // actor_init

//-----------------------------------------------------------------------------------------------

/**
  * @defgroup actor_public Actor Public Functions
  * @{
  */

/**
  * @brief Map a palette from one index to another for the given actor.
  *
  * This function maps a palette entry for the given actor. The palette index
  * dest_idx will be overwritten with the default palette entry at src_idx.
  *
  * Actors are using a slightly different palette than the background and object rendering, as index
  * zero needs to stay reserved for the transparent color. The default palette for actors is using
  * index 1 for black, so the color at index 1 (blue for EGA and Amiga style rendering) is not
  * available for actors. Therefore, actors that need blue in their costume need to map blue to one
  * of the other palette entries (eg. for Dave in MM).
  *
  * Zak resets the palette when changing costumes. MM allocates custom actor palettes
  * on demand and keeps its palette index in the actor state.
  *
  * @param actor_id The id of the actor to map the palette for.
  * @param dest_idx The destination palette index to map the source palette to.
  * @param src_idx The source palette index to map to the destination index.
  */
void actor_map_palette(uint8_t actor_id, uint8_t dest_idx, uint8_t src_idx)
{
#ifdef SCUMM_V3
  /* v3, v4: each actor has its own table, id + 1: the colours a script gives,
   * over those of its costume (filled in as it is drawn) */
  gfx_set_palette((uint8_t)(actor_id + 1), dest_idx, src_idx & 15, 0, 0);
}
#else
#ifdef GAME_MM
  uint8_t actor_palette = actors.palette_idx[actor_id];
  if (actor_palette == 1) {
    // actor not yet using custom palette
    if (vm_state.num_actor_palettes == 14) {
      fatal_error(ERR_TOO_MANY_ACTOR_PALETTES);
    }
    actor_palette = ++vm_state.num_actor_palettes;
    actors.palette_idx[actor_id] = actor_palette;
  }
#endif
  SAVE_CS_AUTO_RESTORE
  MAP_CS_GFX
#ifdef GAME_MM
  uint8_t r, g, b;
  gfx_get_palette(0, src_idx, &r, &g, &b);
  gfx_set_palette(actor_palette, dest_idx, r, g, b);
#else
  uint8_t palette_idx = actor_id + 1;
  gfx_copy_palette(palette_idx, src_idx, dest_idx);
#endif
}
#endif

void actor_put_in_room(uint8_t actor_id, uint8_t room_no)
{
#ifndef GAME_MM
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
#endif
  if (actor_id >= NUM_ACTORS || actors.room[actor_id] == room_no) {
    return;   /* never index past the actor table */
  }

  if (actor_is_in_current_room(actor_id)) {
    remove_local_actor(actor_id);
    vm_update_actors();
  }

  actors.room[actor_id] = room_no;
  if (room_no == VAR_DIRECT8(VAR_SELECTED_ROOM)) {
    add_local_actor(actor_id);
    vm_update_actors();
  }
}

void actor_remove_all(void)
{
  SAVE_CS_AUTO_RESTORE
  SAVE_DS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV

  uint8_t new_room = VAR_DIRECT8(VAR_SELECTED_ROOM);
  for (uint8_t local_id = 0; local_id < MAX_LOCAL_ACTORS; ++local_id) {
    uint8_t global_id = local_actors.global_id[local_id];
    if (global_id != 0xff && actors.room[global_id] != new_room) {
      remove_local_actor(global_id);
    }
  }
  
  vm_update_actors();
}

void actor_new_room(void)
{
  SAVE_CS_AUTO_RESTORE
  SAVE_DS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV

  uint8_t new_room = VAR_DIRECT8(VAR_SELECTED_ROOM);
  
  vm_update_actors();

  if (new_room == 0) {
    return;
  }

  uint8_t num_actors = VM_ACTOR_COUNT;
  for (uint8_t actor_id = 0; actor_id < num_actors; ++actor_id) {
    if (actors.room[actor_id] == new_room && actors.local_id[actor_id] == 0xff) {
      add_local_actor(actor_id);
    }
  }
}

void actor_change_costume(uint8_t actor_id, uint8_t costume_id)
{
#ifndef GAME_MM
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
#endif
  uint8_t local_id = actors.local_id[actor_id];
  if (local_id != 0xff) {
    deactivate_costume(actor_id);
    actors.costume[actor_id] = costume_id;
    activate_costume(actor_id);
#ifndef GAME_MM
    actor_place_at(actor_id, actors.x[actor_id], actors.y[actor_id]);
#endif
    reset_animation(local_id);
    vm_update_actors();
  }
  else {
    actors.costume[actor_id] = costume_id;
  }
#ifndef GAME_MM
  SAVE_CS_AUTO_RESTORE
  MAP_CS_GFX
  gfx_reset_actor_palette(actor_id + 1);
#endif
#ifdef SCUMM_V3
  {
    SAVE_CS_AUTO_RESTORE
    MAP_CS_GFX
    gfx_reset_actor_palette(actor_id + 1);  /* (a new costume, its colours) */
  }
#endif
}

/**
  * @brief Find the actor at the given position.
  *
  * This function is used to find the actor at the given position. The actor is found by checking
  * the current position and bounding box of all local actors. If the actor is found, the actor's
  * id is returned. If no actor is found at the given position, the function returns 0.
  *
  * @param x The x position to check for an actor.
  * @param y The y position to check for an actor.
  * @return The id of the actor at the given position, or 0 if no actor is found.
  */
uint8_t actor_find(uint8_t x, uint8_t y)
{
#ifndef SCUMM_V3
  /* ScummVM examines actor IDs in order, excluding the current ego. */
  uint8_t ego = VAR_DIRECT8(VAR_SELECTED_ACTOR);
  for (uint8_t actor_id = 1; actor_id < NUM_ACTORS; ++actor_id) {
    uint8_t local_id = actors.local_id[actor_id];
    if (local_id == 0xff || actor_id == ego || !actors.costume[actor_id]) {
      continue;
    }

    uint16_t x1 = local_actors.bounding_box_x[local_id];
    uint16_t x2 = x1 + local_actors.bounding_box_width[local_id];
    int16_t y2 = (int16_t)actors.y[actor_id] * 2;
    int16_t y1 = y2 - 80;
    int16_t pixel_y = (int16_t)y * 2;
    /* The V2 interpreter treats out-of-range top positions specially. */
    if ((uint16_t)y1 > 128) {
      y1 = 1;
    }
    if (x >= x1 && x < x2 && pixel_y >= y1 && pixel_y <= y2) {
      return actor_id;
    }
  }
  return 0;
#else

  for (uint8_t local_id = 0; local_id < MAX_LOCAL_ACTORS; ++local_id) {
    uint8_t actor_id = local_actors.global_id[local_id];
    if (actor_id == 0xff || actor_id == last_selected_actor || !actors.costume[actor_id]) {
      continue;
    }

    uint8_t width = local_actors.bounding_box_width[local_id];
    uint8_t height = local_actors.bounding_box_height[local_id];
    uint8_t x1 = local_actors.bounding_box_x[local_id];
    uint8_t x2 = x1 + width;
    int16_t y2 = actors.y[actor_id];
    const uint8_t actor_height = 40;  // default actor height assumed to be 40*2 pixels
    int16_t y1 = y2 > actor_height ? y2 - actor_height : 0;
    if (x >= x1 && x < x2 && y > y1 && y <= y2) {
      return actor_id;
    }
  }
  return 0;

#endif
}

void actor_place_at(uint8_t actor_id, uint8_t x, uint8_t y)
{
#ifdef SCUMM_V3
  actor_place_pixels_v3(actor_id, (int16_t)x << 3, (int16_t)y << 1);
#else
#ifndef GAME_MM
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
#endif
  uint8_t local_id = actors.local_id[actor_id];
  if (local_id != 0xff) {
#ifndef GAME_MM
    uint8_t prev_walking_state = local_actors.walking[local_id];
#endif
#ifdef SCUMM_V3
    uint8_t cur_box = actor_position_box_v3(actor_id, &x, &y);
#else
    uint8_t cur_box = walkbox_correct_position_to_closest_box(actor_id, &x, &y);
#endif
    local_actors.walk_to_box[local_id] = cur_box;
    local_actors.cur_box[local_id]     = cur_box;
    local_actors.next_box[local_id]    = cur_box;
    local_actors.walk_to_x[local_id]   = x;
    local_actors.walk_to_y[local_id]   = y;
    local_actors.next_x[local_id]      = x;
    local_actors.next_y[local_id]      = y;
    local_actors.walk_step_x[local_id] = 0;
    local_actors.walk_step_y[local_id] = 0;
#ifdef SCUMM_V3
    local_actors.masking[local_id] = actor_box_mask_v3(actor_id, cur_box);
#else
    local_actors.masking[local_id]     = walkbox_get_box_masking(cur_box);
#endif
    local_actors.walking[local_id]     = WALKING_STATE_STOPPED;
#ifndef GAME_MM
    local_actors.sound_count[local_id] = 0;
#endif
    
    update_walk_direction(local_id);
    
    actors.x[actor_id]                 = local_actors.walk_to_x[local_id];
    actors.y[actor_id]                 = local_actors.walk_to_y[local_id];
    actors.dir[actor_id]               = local_actors.walk_dir[local_id];
#ifndef GAME_MM
    if (prev_walking_state != WALKING_STATE_STOPPED) {
      
#ifdef SCUMM_V3
    actor_start_frame_v3(local_id, 58);
#else
    actor_start_animation(local_id, ANIM_STANDING + actors.dir[actor_id]);
#endif
    }
#endif

    vm_update_actors();
  }
  else {
    actors.x[actor_id] = x;
    actors.y[actor_id] = y;
  }
#ifdef SCUMM_V3
  actors.v3[actor_id].x = actors.v3[actor_id].dest_x = (int16_t)actors.x[actor_id] << 3;
  actors.v3[actor_id].y = actors.v3[actor_id].dest_y = (int16_t)actors.y[actor_id] << 1;
#endif
#endif
}

void actor_walk_to(uint8_t actor_id, uint8_t x, uint8_t y, uint8_t target_dir)
{
#ifdef SCUMM_V3
  actor_walk_pixels_v3(actor_id, (int16_t)x << 3, (int16_t)y << 1, target_dir);
#else
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
  if (!actor_is_in_current_room(actor_id)) {
    actors.x[actor_id] = x;
    actors.y[actor_id] = y;
#ifdef SCUMM_V3
    actors.v3[actor_id].x = actors.v3[actor_id].dest_x = (int16_t)x << 3;
    actors.v3[actor_id].y = actors.v3[actor_id].dest_y = (int16_t)y << 1;
#endif
    if (target_dir != 0xff) {
      actors.dir[actor_id] = target_dir;
    }
    return;
  }

  uint8_t local_id = actors.local_id[actor_id];
#ifdef SCUMM_V3
  /* initActor(0) can re-enable boxes after an ignore-boxes walk. */
  if (!actors.v3[actor_id].ignore_boxes && local_actors.cur_box[local_id] == 0xff) {
    actor_place_at(actor_id, actors.x[actor_id], actors.y[actor_id]);
  }
#endif
#ifdef SCUMM_V3
  local_actors.walk_to_box[local_id] = actor_position_box_v3(actor_id, &x, &y);
#else
  local_actors.walk_to_box[local_id] = walkbox_correct_position_to_closest_box(actor_id, &x, &y);
#endif
  local_actors.walk_to_x[local_id]   = x;
  local_actors.walk_to_y[local_id]   = y;
  local_actors.target_dir[local_id]  = target_dir;
#ifdef SCUMM_V3
  actors.v3[actor_id].dest_x = (int16_t)x << 3;
  actors.v3[actor_id].dest_y = (int16_t)y << 1;
#endif
  
  if (is_walk_to_done(actor_id, local_id)) {
    if (local_actors.walking[local_id] == WALKING_STATE_STOPPED && 
        (target_dir == 0xff || actors.dir[actor_id] == target_dir))
    {
      return;
    }
    local_actors.walking[local_id] = WALKING_STATE_CONTINUE;
    stop_walking(local_id);
  }
  else {
    local_actors.walking[local_id] |= WALKING_STATE_RESTART;
  }
#endif
}

void actor_walk_to_object(uint8_t actor_id, uint16_t object_id)
{
  SAVE_DS_AUTO_RESTORE

  if (!actor_is_in_current_room(actor_id)) {
    return;
  }
#ifdef SCUMM_V3
  {
    int16_t px, py;
    uint8_t pdir;
    if (vm_get_object_walk_v3(object_id, &px, &py, &pdir)) {
      actor_walk_pixels_v3(actor_id, px, py, pdir);
    }
    return;
  }
#else
  struct object_code *object_hdr = vm_get_room_object_hdr(object_id);
  if (!object_hdr) {
    return;
  }

  // debug_out("object: %u", object_id);

  uint8_t x             = object_hdr->walk_to_x;
  uint8_t y             = (object_hdr->walk_to_y_and_preposition & 0x1f) << 2;
  uint8_t obj_actor_dir = object_hdr->height_and_actor_dir & 0x03;

  walkbox_correct_position_to_closest_box(actor_id, &x, &y);
  actor_walk_to(actor_id, x, y, obj_actor_dir);
#endif
}

void actor_stop_and_turn(uint8_t actor_id, uint8_t dir)
{
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV  // needed for private stop_walking() function
  uint8_t local_id = actors.local_id[actor_id];
  if (local_id == 0xff) {
    actors.dir[actor_id] = dir;
    return;
  }

  uint8_t walk_state = local_actors.walking[local_id];
  if (walk_state != WALKING_STATE_STOPPING && 
      walk_state != WALKING_STATE_FINISHED && 
      walk_state != WALKING_STATE_STOPPED)
  {
    stop_walking(local_id);
  }

  uint8_t cur_box                    = local_actors.cur_box[local_id];
  local_actors.walk_to_box[local_id] = cur_box;
  local_actors.next_box[local_id]    = cur_box;
  local_actors.walking[local_id]     = WALKING_STATE_STOPPING;
  local_actors.walk_to_x[local_id]   = actors.x[actor_id];
  local_actors.walk_to_y[local_id]   = actors.y[actor_id];
  local_actors.target_dir[local_id]  = dir;
}

#ifndef SCUMM_V3
/* Preserve the existing walk and its destination while facing a target. */
void actor_turn_v2(uint8_t actor_id, uint8_t dir)
{
  uint8_t local_id = actors.local_id[actor_id];
  if (local_id == 0xff) {
    return;
  }
  local_actors.walking[local_id] =
      (local_actors.walking[local_id] & (uint8_t)~WALKING_FACE_MASK) |
      WALKING_FACE_PENDING | ((dir & 3) << 4);
}
#endif

void actor_next_step(uint8_t local_id)
{
  if (local_actors.walking[local_id] == WALKING_STATE_STOPPED) {
    return;
  }

  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
  uint8_t actor_id = local_actors.global_id[local_id];
  vm_update_actors();

#ifndef SCUMM_V3
  if (local_actors.walking[local_id] & WALKING_FACE_PENDING) {
    uint8_t dir = (local_actors.walking[local_id] >> 4) & 3;
    dir = correct_direction(local_id, dir);
    if (actors.dir[actor_id] == dir || turn_to_direction(local_id, dir)) {
      local_actors.walking[local_id] &= (uint8_t)~WALKING_FACE_MASK;
    }
    return;
  }
#endif

  if (is_walk_to_done(actor_id, local_id)) {  // if actor x/y pos equals walk_to x/y pos
    stop_walking(local_id); // handles stopping state machine (eg. turning to target dir if needed, which can take multiple frames)
    return;
  }

  uint8_t old_walk_dir = local_actors.walk_dir[local_id];

  if (local_actors.walking[local_id] & WALKING_STATE_RESTART) {
    start_walking(local_id);
  }
  else if (is_next_walk_to_point_reached(actor_id, local_id)) {
    local_actors.cur_box[local_id] = local_actors.next_box[local_id];
    start_walking(local_id);
  }

#ifdef SCUMM_V3
  /* No way there: start_walking stopped him where he is. (A step here would
   * be one of his last walk's, off that place, and he'd go on for good.) */
  if (is_walk_to_done(actor_id, local_id)) {
    return;
  }
  if (local_actors.walk_dir[local_id] != old_walk_dir) {
    return;
  }

  update_walk_direction(local_id);
  if (local_actors.walk_dir[local_id] != old_walk_dir) {
    return;
  }
#else
  /* a new direction costs a cycle only if the actor has to turn to it
   * (ScummVM calcMovementFactor steps at once when it already faces it) */
  update_walk_direction(local_id);
  if (local_actors.walk_dir[local_id] != old_walk_dir &&
      actors.dir[actor_id] != local_actors.walk_dir[local_id]) {
    return;
  }
#endif

  if (actors.dir[actor_id] != local_actors.walk_dir[local_id]) {
    //debug_out("turn");
    turn_to_direction(local_id, local_actors.walk_dir[local_id]);
    return;
  }
  // make sure we reset the walking state if no turning is happening, otherwise a stale walking state of a turn might trigger a 
  // restart of anmiation at the next box boundary (when start_walking is triggered again)
  local_actors.walking[local_id] = WALKING_STATE_CONTINUE;

  do_step(actor_id, local_id);
#ifdef WALK2
  /* WALK2 (the default for Loom and Indy 3): twice the ground an update, for when updates are half the
   * game's rate.  A corner of the walk still takes its own update. */
  if (!is_next_walk_to_point_reached(actor_id, local_id)) {
    do_step(actor_id, local_id);
  }
#endif
}

void actor_start_animation(uint8_t local_id, uint8_t animation)
{
  switch (animation & 0xfc) {
    case 0xf4: {
#ifdef SCUMM_V3
      actor_stop_and_turn(local_actors.global_id[local_id], animation & 0x03);
#else
      /* V2 turns first, then continues any walk already in progress. */
      actor_turn_v2(local_actors.global_id[local_id], animation & 0x03);
#endif
      return;
    }
    case 0xf8: {
      uint8_t new_dir = animation & 0x03;
      // keep animation and just change direction (but immediately, no turning)
#ifndef SCUMM_V3
      /* ScummVM's immediate turn cancels a pending turn, not the walk. */
      local_actors.walking[local_id] &= (uint8_t)~WALKING_FACE_MASK;
#endif
      if (local_actors.walking[local_id] == WALKING_STATE_FINISHED) {
        local_actors.walking[local_id] = WALKING_STATE_STOPPED;
      }
      actor_change_direction(local_id, new_dir);
      local_actors.walk_dir[local_id] = new_dir;
      return;
    }
    case 0xfc:
      // stop walk-to animation
      local_actors.target_dir[local_id] = 0xff;   // keep direction as is when stopping
      // Stop walking will make the actor stop in this cycle already, but will only set
      // the walking state to WALKING_STATE_STOPPING, as it needs to finish turning the
      // character to its target direction in following steps. As we want to stop immediately
      // here, we set the walking state to WALKING_STATE_STOPPED directly.
      SAVE_CS
      MAP_CS_MAIN_PRIV
      stop_walking(local_id);
      RESTORE_CS
      local_actors.walking[local_id] = WALKING_STATE_STOPPED;
      return;
  }

#ifdef SCUMM_V3
  decode_animation_v3(local_id, animation);
}

/* ScummVM ClassicCostumeLoader::costumeDecodeData: the frame is a
 * chore number, and the costume table is indexed by frame * 4 + facing.
 * This path must bypass animateActor's F4/F8/FC command interpretation. */
void actor_start_frame_v3(uint8_t local_id, uint8_t frame)
{
  uint8_t actor_id = local_actors.global_id[local_id];
  actor_v3_t *a = &actors.v3[actor_id];
  switch (frame) {
    case 56: frame = a->init_frame; break;
    case 57: frame = a->walk_frame; break;
    case 58: frame = a->stand_frame; break;
    case 59: frame = a->talk_start; break;
    case 60: frame = a->talk_stop; break;
  }
  if (!actors.costume[actor_id]) return;
  if (frame == a->init_frame) {
    uint8_t i;
    set_cel_arrays(local_id);
    cel_stopped[local_id] = 0;
    for (i = 0; i < CEL_LEVELS; ++i) {
      cel_level_animation[i] = 0xff;
      cel_level_cmd_offs[i] = 0xffff;
      cel_level_first_cmd_offs[i] = 0;
      cel_level_num_cmd_offs[i] = 0;
    }
  }
  cel_anim_counter[local_id] = 0;
  decode_animation_v3(local_id, ((uint16_t)frame << 2) + actors.dir[actor_id]);
}

static void decode_animation_v3(uint8_t local_id, uint16_t animation)
{
#endif
  uint8_t actor_id = local_actors.global_id[local_id];
  if (actors.costume[actor_id] == 0) {
    return;
  }

  set_cel_arrays(local_id);

  SAVE_DS_AUTO_RESTORE
  // makes sure we can access the costume resource with MAPPED_COSTUME macro
  map_ds_resource(local_actors.res_slot[local_id]);

  //debug_out("Local actor %d start animation %d", local_id, animation);
  if (animation > MAPPED_COSTUME->num_animations || !MAPPED_COSTUME->animation_offsets[animation]) {
    return;
  }
  uint8_t *anim_ptr = NEAR_U8_PTR(RES_MAPPED + MAPPED_COSTUME->animation_offsets[animation]);
  uint16_t cel_level_mask = *((uint16_t *)anim_ptr);
  anim_ptr += 2;
  uint8_t *commands = NEAR_U8_PTR(RES_MAPPED + MAPPED_COSTUME->animation_commands_offset);
  uint16_t limb_bit = 1;
  for (uint8_t level = 0; level < CEL_LEVELS; ++level) {
    if (cel_level_mask & 0x8000) {
      uint8_t extra = 0;
#ifdef SCUMM_V4
      /* v4: the command offset is a word, low byte first (costume_swap
       * leaves it: it needn't be aligned) */
      uint16_t offset = anim_ptr[0] | ((uint16_t)anim_ptr[1] << 8);
      anim_ptr += 2;
#define NO_OFFSET 0xffff
#else
      uint8_t offset = *anim_ptr++;
#define NO_OFFSET 0xff
#endif
      if (offset != NO_OFFSET) extra = *anim_ptr++;
#ifdef SCUMM_V3
      if (only_level != 0xff && only_level != level) {
      }
      else
#endif
      if (offset == NO_OFFSET) {
        cel_level_cmd_offs[level] = 0xffff;
        cel_level_first_cmd_offs[level] = 0;
        cel_level_num_cmd_offs[level] = 0;
        cel_level_animation[level] = (uint8_t)animation;
      }
      else {
        uint8_t command = commands[offset];
        if (command == 0x79) cel_stopped[local_id] |= limb_bit;
        else if (command == 0x7a) cel_stopped[local_id] &= (uint16_t)~limb_bit;
        else {
          cel_level_cmd_offs[level] = offset;
          cel_level_first_cmd_offs[level] = (uint8_t)offset;
          cel_level_num_cmd_offs[level] = extra;
          cel_level_animation[level] = (uint8_t)animation;
        }
      }
    }
    limb_bit <<= 1;
    cel_level_mask <<= 1;
  }

  vm_update_actors();
}

void actor_update_animation(uint8_t local_id)
{
  uint8_t global_id = local_actors.global_id[local_id];
  if (!actors.costume[global_id]) return;
  map_ds_resource(local_actors.res_slot[local_id]);
  uint8_t *commands = NEAR_U8_PTR(RES_MAPPED + MAPPED_COSTUME->animation_commands_offset);
  uint8_t redraw = 0;
  set_cel_arrays(local_id);
  for (uint8_t level = 0; level < CEL_LEVELS; ++level) {
    uint16_t current = cel_level_cmd_offs[level];
    if (current != 0xffff) {
      uint8_t old_code = commands[current] & 0x7f;
      if (commands[current] & 0x80) ++local_actors.sound_count[local_id];
#ifdef SCUMM_V4
      /* only the first offset's low byte is kept: it is at most 127 back */
      uint16_t first = current - (uint8_t)((uint8_t)current - cel_level_first_cmd_offs[level]);
#else
      uint16_t first = cel_level_first_cmd_offs[level];
#endif
      uint8_t flags = cel_level_num_cmd_offs[level];
      uint16_t end = first + (flags & 0x7f);
      uint8_t advances = 0;
      for (;;) {
        if (current >= end) {
          if (!(flags & 0x80)) current = first;
        }
        else ++current;
        uint8_t command = commands[current];
        if (command == 0x7c) ++cel_anim_counter[local_id];
        else if (command == 0x78) ++local_actors.sound_count[local_id];
        if ((command != 0x78 && command != 0x7c) || first == end || ++advances == 128)
          break;
      }
      cel_level_cmd_offs[level] = current;
      if ((commands[current] & 0x7f) != old_code) redraw = 1;
    }
  }
  if (redraw) vm_update_actors();
}

/**
  * @brief Sorts all local actors by their y position and draws them to the backbuffer.
  *
  * @note The function will change CS and DS and not restore them.
  */
void actor_sort_and_draw_all(void)
{
  MAP_CS_GFX
  gfx_reset_actor_drawing();

  // sorting all local actors
  uint8_t sorted_actors[MAX_LOCAL_ACTORS];
  uint8_t num_local_actors = 0;
  for (uint8_t i = 0; i < NUM_ACTORS; ++i) {
    if (actors.local_id[i] != 0xff) {
      sorted_actors[num_local_actors++] = i;
    }
  }

  /* Keep the original tie ordering. Reuse its result while membership
   * and depth are unchanged (costume/animation changes don't affect it). */
#ifndef SCUMM_V3
  static uint8_t cached_order[MAX_LOCAL_ACTORS];
#ifdef SCUMM_V3
  static int16_t cached_y[MAX_LOCAL_ACTORS];
#else
  static uint8_t cached_y[MAX_LOCAL_ACTORS];
#endif
  static uint8_t cached_count;
#endif
  uint8_t order_kept = num_local_actors == cached_count;
  if (order_kept) {
    for (uint8_t i = 0; i < cached_count; ++i) {
      uint8_t id = cached_order[i];
#ifdef SCUMM_V3
      if (actors.local_id[id] == 0xff || actors.v3[id].y != cached_y[i]) {
#else
      if (actors.local_id[id] == 0xff || actors.y[id] != cached_y[i]) {
#endif
        order_kept = 0;
        break;
      }
    }
  }
  if (order_kept) {
    memcpy(sorted_actors, cached_order, num_local_actors);
  }
  else {
  for (uint8_t i = 0; i < num_local_actors; ++i) {
    for (uint8_t j = 0; j < num_local_actors; ++j) {
      uint8_t actor_id_i = sorted_actors[i];
      uint8_t actor_id_j = sorted_actors[j];
#ifdef SCUMM_V3
      if (actors.v3[actor_id_i].y < actors.v3[actor_id_j].y) {
#else
      if (actors.y[actor_id_i] < actors.y[actor_id_j]) {
#endif
        uint8_t tmp = sorted_actors[i];
        sorted_actors[i] = sorted_actors[j];
        sorted_actors[j] = tmp;
      }
    }
  }
    for (uint8_t i = 0; i < num_local_actors; ++i) {
      cached_order[i] = sorted_actors[i];
#ifdef SCUMM_V3
      cached_y[i] = actors.v3[sorted_actors[i]].y;
#else
      cached_y[i] = actors.y[sorted_actors[i]];
#endif
    }
    cached_count = num_local_actors;
  }

  // iterate over all sorted actors and draw their current cels on all cel levels
  for (uint8_t i = 0; i < num_local_actors; ++i) {
    uint8_t global_id = sorted_actors[i];
    if (actors.costume[global_id]) {
      uint8_t local_id = actors.local_id[global_id];
      actor_draw(local_id);
    }
  }

  gfx_finalize_actor_drawing();
}

/**
  * @brief Draw the actor with the given local id.
  * 
  * This function draws the actor with the given local id to the backbuffer, allocating a canvas
  * of character data for the actor. The actor is drawn at its current position, using the current
  * cel animation for each cel level. The actor is drawn with the current direction and masking.
  *
  * Drawing the actor is done in the following steps:
  * 1. Determine the bounding box for all cels of the actor, relative to the actor's position.
  * 2. Allocate an empty canvas for the actor, if the actor is visible on screen.
  * 3. Draw all cels to the allocated canvas.
  * 4. Apply background and object maskings to the actor canvas.
  * 
  * @param local_id The local id of the actor to draw.
  */
void actor_draw(uint8_t local_id)
{
  uint8_t global_id = local_actors.global_id[local_id];
  
#ifdef SCUMM_V3
  actor_v3_t *v3 = &actors.v3[global_id];
  int16_t pos_x = v3->x;
  int16_t pos_y = v3->y - v3->elevation;
#ifdef GAME_INDY3
  /* ScummVM (bug #2556): Henry has no small costume in room 12; he is
   * drawn at scale 0x50 there (v3 games set 0xFF at every box change) */
  if (global_id == 2) {
    uint8_t henry = actors.costume[2] == 7 && VAR_DIRECT8(VAR_SELECTED_ROOM) == 12;
    if (henry) v3->scale_x = v3->scale_y = 0x50;
    else if (v3->scale_x == 0x50) v3->scale_x = v3->scale_y = 255;
  }
#endif
#else
  uint16_t pos_x = actors.x[global_id];
  pos_x <<= 3; // convert to pixel position

  uint8_t pos_y = actors.y[global_id] - actors.elevation[global_id];
  pos_y <<= 1; // convert to pixel position
#endif

  uint8_t masking = local_actors.masking[local_id];
#ifdef SCUMM_V3
  /* (drawActorCostume) class 21, always clipped: the clouds of Monkey
   * Island's title. 20, never */
  if (v3_obj_class(global_id, 21)) {
    masking = 1;
  }
  else if (v3_obj_class(global_id, 20)) {
    masking = 0;
  }
#endif
  int16_t min_x   = 0x7fff;
#ifdef SCUMM_V3
  int16_t min_y   = 0x7fff;
  int16_t max_x   = -0x7fff;
  int16_t max_y   = -0x7fff;
#else
  int16_t min_y   = 0xff;
  int16_t max_x   = 0;
  int16_t max_y   = 0;
#endif

  map_ds_resource(local_actors.res_slot[local_id]);
  uint8_t *anim_cmds = NEAR_U8_PTR(RES_MAPPED + MAPPED_COSTUME->animation_commands_offset);
#ifdef C64_ACTORS
  c64_half = MAPPED_COSTUME->disable_mirroring_and_format & 1;
#endif

  uint16_t *cmd_offsets = local_actors.cel_level_cmd_offs[local_id];
  uint16_t *cel_level_table_offset = MAPPED_COSTUME->level_table_offsets;

  uint16_t stopped = cel_stopped[local_id];
  // step 1: determine bounding box, relative position and image pointers for all cels
  uint8_t mirror = actors.dir[global_id] == 0 && !(MAPPED_COSTUME->disable_mirroring_and_format & 0x80);
#ifdef SCUMM_V4
  int16_t dx = 0;                     /* (small-header costumes: from the feet) */
  int16_t dy = 0;
#else
  int16_t dx = -72;
  int16_t dy = -100;
#endif

  for (uint8_t level = 0; level < CEL_LEVELS; ++level) {
    //debug_out("level %d", level);
    
    uint16_t cmd_offset = cmd_offsets[level];
    cel_data[level] = NULL;
    uint8_t hidden = U8(stopped & 1);
    stopped >>= 1;

    if (cmd_offset != 0xffff && !hidden && (anim_cmds[cmd_offset] & 0x7f) != 0x7b) {
      uint8_t cmd = anim_cmds[cmd_offset] & 0x7f;

      uint16_t *cel_ptrs_for_cur_level = NEAR_U16_PTR(RES_MAPPED + cel_level_table_offset[level]);

      uint16_t cel_offs = cel_ptrs_for_cur_level[cmd];

#ifdef FAR_CELS
      /* Chaos's costume is 34K and the data window shows 24K at most: each
       * cel is mapped by itself, by its page in the costume */
      struct costume_cel *cur_cel_data;
      cel_data[level] = (struct costume_cel *)cel_offs;
      map_ds_resource(local_actors.res_slot[local_id] + (uint8_t)(cel_offs >> 8));
      cur_cel_data = (struct costume_cel *)(RES_MAPPED + (uint8_t)cel_offs);
#else
      struct costume_cel *cur_cel_data = (struct costume_cel*)(RES_MAPPED + cel_offs);
      cel_data[level] = cur_cel_data;
#endif

      // calculate scene x position in pixels for this actor cel image
      int16_t cel_x    = pos_x;
#ifdef C64_ACTORS
      uint16_t cel_width = cur_cel_data->width << c64_half;   /* (on screen) */
#else
#define cel_width cur_cel_data->width
#endif
      int16_t dx_level = dx + cur_cel_data->offset_x;
#ifndef SCUMM_V3
      if (mirror) {
        cel_x -= dx_level + cel_width - 16;
      }
      else {
        cel_x += dx_level + 8;
      }

      // calculate scene y position in pixels for this actor cel image
      int16_t dy_level = dy + cur_cel_data->offset_y;
      int16_t cel_y    = pos_y + dy_level;
#else
      int16_t dy_level = dy + cur_cel_data->offset_y;
      int16_t cel_y;
      actor_scale_layout_t layout;
      actor_scale_layout(dx_level, dy_level, cur_cel_data->width, cur_cel_data->height,
                         mirror, v3->scale_x, v3->scale_y, &layout);
      cel_x += layout.x;
      cel_y = pos_y + layout.y;
      level_phase_x[level] = layout.phase_x;
      level_phase_y[level] = layout.phase_y;
#endif
      
      // adjust bounding box for all cels
      //debug_out("min_y %d, cel_y %d, max_y %d", min_y, cel_y, max_y);
      min_x = min(min_x, cel_x);
      min_y = min(min_y, cel_y);
#ifdef SCUMM_V3
      max_x = max(max_x, cel_x + (int16_t)layout.width);
      max_y = max(max_y, cel_y + (int16_t)layout.height);
#else
      max_x = max(max_x, cel_x + (int16_t)cel_width);
      max_y = max(max_y, cel_y + (int16_t)cur_cel_data->height);
#endif

      // remember position for this cel level
      level_pos_x[level] = cel_x;
#ifdef SCUMM_V3
      level_pos_y[level] = cel_y;
#else
      level_pos_y[level] = U8(cel_y);
#endif

      // adjust actor global cel offsets (for offsetting subsequent cels)
      dx += cur_cel_data->move_x;
      dy -= cur_cel_data->move_y;
#ifdef FAR_CELS
      map_ds_resource(local_actors.res_slot[local_id]);
#endif
    }
  }

#ifdef SCUMM_V3
  if (min_x >= max_x || min_y >= max_y) return;
#ifdef CROP_ACTORS
  /* A big one that is partly off the screen (Loom's swan: the neck, 102 by
   * 121, beside the head): only what shows, or the canvases don't hold both.
   * The scaled cels' drawing keeps to the canvas. */
  gfx_crop_cels = 0;
  if (max_x - min_x <= 255 && (uint16_t)(max_x - min_x) * (uint8_t)(max_y - min_y) > 0x2000u) {
    int16_t left = ((int16_t)camera_x - 20) * 8;
    if (min_x < left) { min_x = left; gfx_crop_cels = 1; }
    if (max_x > left + 320) { max_x = left + 320; gfx_crop_cels = 1; }
    if (min_x >= max_x) return;
  }
#endif
  if (max_x - min_x > 255 || max_y - min_y > 255) return;
#endif
  uint8_t width  = U8(max_x - min_x);
  uint8_t height = U8(max_y - min_y);

  local_actors.bounding_box_x[local_id]      = U8(min_x >> 3);
  local_actors.bounding_box_y[local_id]      = U8(min_y >> 1);
  local_actors.bounding_box_width[local_id]  = U8((U16(width) + 7) >> 3);         // rounding up to next multiple of 8 pixels
  local_actors.bounding_box_height[local_id] = U8((U16(height) + 1) >> 1); // rounding up to next multiple of 2 pixels

  // step 2: allocate an empty canvas for the actor 
  //debug_out("prepare min_x %d, min_y %d, width %d, height %d", min_x, min_y, width, height);
  uint8_t palette;
  if (LIGHTS_VALUE() >= 11) {
#if defined(SCUMM_V3)
    palette = global_id + 1;
    {
      uint8_t c, *map = actor_remap[palette];
      map_ds_resource(local_actors.res_slot[local_id]);
      for (c = 0; c < 16; ++c) {
        if (map[c] == 0xFF) {
#ifdef SCUMM_V4
          map[c] = MAPPED_COSTUME->palette[c] & 15;
#else
          map[c] = c;
#endif
        }
      }
#ifndef SCUMM_V4
      /* the one the costume draws black with (0 lets what's behind through) */
      map[MAPPED_COSTUME->color & 15] = map[0];
#endif
    }
#elif defined(GAME_MM)
    palette = actors.palette_idx[global_id];
#else
    palette = global_id + 1;
#endif
  }
  else {
    palette = 15; // palette 15 is used for actor drawing in dark rooms
  }
#ifdef POSE_CACHE
  gfx_pose_costume(actors.costume[global_id]);
#endif
  if (!gfx_prepare_actor_drawing(local_id, min_x, (gfx_actor_y_t)min_y, width, height, palette)) {
    // actor is outside of screen
    return;
  }

  // step 3: draw all cels to the allocated canvas
  for (uint8_t level = 0; level < CEL_LEVELS; ++level) {
    if (cel_data[level] != NULL) {
      uint8_t x = U8(level_pos_x[level] - min_x);
      uint8_t y = U8(level_pos_y[level] - min_y);
#ifdef C64_ACTORS
      x >>= c64_half;                   /* (canvas columns) */
#endif
#ifdef FAR_CELS
      {
        uint16_t offs = (uint16_t)cel_data[level];
        gfx_cel_page = local_actors.res_slot[local_id] + (uint8_t)(offs >> 8);
        map_ds_resource(gfx_cel_page);
        cel_data[level] = (struct costume_cel *)(RES_MAPPED + (uint8_t)offs);
      }
#endif
#ifdef CROP_ACTORS
#define CEL_X (level_pos_x[level] - min_x)
#else
#define CEL_X x
#endif
#ifdef SCUMM_V3
      gfx_draw_actor_cel_scaled(CEL_X, y, cel_data[level], mirror, v3->scale_x, v3->scale_y,
                               level_phase_x[level], level_phase_y[level]);
#else
      gfx_draw_actor_cel(x, y, cel_data[level], mirror);
#endif
    }
  }

  // step 4: apply background and object maskings to actor canvas
  // (the CoCo also finishes the actor here: it may reuse last frame's canvas)
  gfx_apply_actor_masking(min_x, (gfx_actor_y_t)min_y, masking);
  //debug_out("actor done");
}

#ifdef SCUMM_V3
/* ScummVM actorTalk and stopTalk: only an actor who has started moving his
 * mouth stops, and the narrator (0xff) has none. (Loom's swan is two actors,
 * the head and the neck, and both nodded at the end of a line.) */
static uint8_t mouth_moves;

void actor_start_talking(uint8_t actor_id)
{
  uint8_t local_id = actors.local_id[actor_id];
  if (local_id != 0xff) {
    actor_start_frame_v3(local_id, 59);
    mouth_moves = 1;
  }
}

void actor_stop_talking(uint8_t actor_id)
{
  uint8_t local_id;
  if (actor_id == 0xff || !mouth_moves) return;
  local_id = actors.local_id[actor_id];
  if (local_id == 0xff) return;
  actor_start_frame_v3(local_id, 60);
  mouth_moves = 0;
}
#else
void actor_start_talking(uint8_t actor_id)
{
  uint8_t local_id = actors.local_id[actor_id];
  if (local_id != 0xff) {
        actor_start_animation(local_id, ANIM_TALKING + actors.dir[actor_id]);
  }
}

void actor_stop_talking(uint8_t actor_id)
{
  if (actor_id != 0xff) {
    uint8_t local_id = actors.local_id[actor_id];
    if (local_id == 0xff) {
      return;
    }
        actor_start_animation(local_id, ANIM_MOUTH_SHUT + actors.dir[actor_id]);
  }
  else {
    // stop talking animation for all local actors
    for (uint8_t local_id = 0; local_id < MAX_LOCAL_ACTORS; ++local_id) {
      actor_id = local_actors.global_id[local_id];
      if (actor_id != 0xff) {
            actor_start_animation(local_id, ANIM_MOUTH_SHUT + actors.dir[actor_id]);
      }
    }
  }
}
#endif

uint8_t actor_invert_direction(uint8_t dir)
{
  static const uint8_t dir_invert[4] = {FACING_RIGHT, FACING_LEFT, FACING_BACK, FACING_FRONT};
  return dir_invert[dir];
}

void actor_change_direction(uint8_t local_id, uint8_t dir)
{
  uint8_t actor_id = local_actors.global_id[local_id];
  actors.dir[actor_id] = dir;

  uint8_t *cel_level_animation = local_actors.cel_level_animation[local_id];
  for (uint8_t level = 0; level < CEL_LEVELS; ++level) {
    uint8_t cur_anim = cel_level_animation[level];
    if (cur_anim != 0xff) {
      if ((cur_anim & 3) != dir) {
        uint8_t new_anim = (cur_anim & 0xfc) | dir;
#ifdef SCUMM_V3
        only_level = level;             /* (Actor::setDirection: each its own) */
        decode_animation_v3(local_id, new_anim);
        only_level = 0xff;
#else
        actor_start_animation(local_id, new_anim);
#endif
      }
    }
  }
}

uint8_t actor_get_walkbox(uint8_t actor_id)
{
  uint8_t local_id = actors.local_id[actor_id];
  if (local_id != 0xff) {
    return local_actors.cur_box[local_id];
  }
  return 0xff;
}

/// @} // actor_public

//-----------------------------------------------------------------------------------------------

/**
  * @defgroup actor_private Actor Private Functions
  * @{
  */

/**
 * @brief Updates the cel array pointers in zero page
 * 
 * Some pointers in zero page used for cel animation starting and updating
 * are cached. They need to be updated when switching between local actors.
 *
 * The function checks if the current cached actor id matches the provided local id.
 * If they match, no action is taken. If they don't match, the cached actor id is updated
 * to the provided local id, and the cel array pointers are updated to point to
 * the arrays of the provided local id.
 *
 * @param local_id The local id of the actor to set the cel arrays for.
 */
static void set_cel_arrays(uint8_t local_id)
{
  if (cel_arrays_cur_actor == local_id) return;
  cel_arrays_cur_actor = local_id;
  cel_level_animation = local_actors.cel_level_animation[local_id];
  cel_level_cmd_offs = local_actors.cel_level_cmd_offs[local_id];
  cel_level_first_cmd_offs = local_actors.cel_level_first_cmd_offs[local_id];
  cel_level_num_cmd_offs = local_actors.cel_level_num_cmd_offs[local_id];
}



static uint8_t get_free_local_id(void)
{
  for (uint8_t i = 0; i < MAX_LOCAL_ACTORS; i++) {
    if (local_actors.global_id[i] == 0xff) {
      return i;
    }
  }

  fatal_error(ERR_TOO_MANY_LOCAL_ACTORS);
  return 0xff;
}

static void activate_costume(uint8_t actor_id)
{
  uint8_t local_id = actors.local_id[actor_id];
  if (actors.costume[actor_id]) {
    res_page_t res_slot = res_provide_page(RES_TYPE_COSTUME, actors.costume[actor_id], 0);
    res_activate_costume(res_slot);
    local_actors.res_slot[local_id] = res_slot;
  }
}

static void deactivate_costume(uint8_t actor_id)
{
  uint8_t local_id = actors.local_id[actor_id];
  if (actors.costume[actor_id]) {
    res_deactivate_costume(local_actors.res_slot[local_id]);
#ifdef SCUMM_V3
    {                     /* (still in use if another actor wears it too) */
      uint8_t i;
      for (i = 0; i < MAX_LOCAL_ACTORS; ++i) {
        if (i != local_id && local_actors.global_id[i] != 0xff &&
            actors.costume[local_actors.global_id[i]] == actors.costume[actor_id]) {
          res_activate_costume(local_actors.res_slot[i]);
        }
      }
    }
#endif
  }
}

static void start_walking(uint8_t local_id)
{
  uint8_t actor_id    = local_actors.global_id[local_id];
#ifdef SCUMM_V3
  uint16_t attempts = 0;
#endif
  /* Both versions advance through already-reached legs here. The candidate
   * selector remains version-specific: v2 uses box edges, v3 uses gates. */
  for (;;) {
    uint8_t advance_box;
#ifdef SCUMM_V3
    uint8_t result;
    if (++attempts > (uint16_t)num_walk_boxes * 2 + 2) {
      stop_walking(local_id);
      return;
    }
    result = choose_leg_v3(local_id, &advance_box);
    if (result == WALK_LEG_STOP) { stop_walking(local_id); return; }
    if (result == WALK_LEG_READY) break;
    if (result == WALK_LEG_RETRY) continue;
#else
    uint8_t walk_to_box = local_actors.walk_to_box[local_id];
    if (local_actors.cur_box[local_id] == walk_to_box) {
      local_actors.next_x[local_id]   = local_actors.walk_to_x[local_id];
      local_actors.next_y[local_id]   = local_actors.walk_to_y[local_id];
      local_actors.next_box[local_id] = walk_to_box;
      break;
    }
    calculate_next_box_point(local_id);
    if (!is_next_walk_to_point_reached(actor_id, local_id)) break;
    advance_box = local_actors.next_box[local_id];
#endif
    local_actors.cur_box[local_id] = advance_box;
  }

#ifdef SCUMM_V3
  local_actors.masking[local_id] = actor_box_mask_v3(actor_id, local_actors.cur_box[local_id]);
#else
  local_actors.masking[local_id] = walkbox_get_box_masking(local_actors.cur_box[local_id]);
#endif

  if (is_walk_to_done(actor_id, local_id)) {
    stop_walking(local_id);
    return;
  }
  else {
    calculate_step(local_id);
    uint8_t actor_dir = actors.dir[actor_id];
    uint8_t walk_dir  = local_actors.walk_dir[local_id];
    uint8_t walking   = local_actors.walking[local_id];
    walking &= U8(~WALKING_STATE_RESTART);
    if (walking != WALKING_STATE_CONTINUE) {
      
#ifdef SCUMM_V3
    actor_start_frame_v3(local_id, 57);
#else
    actor_start_animation(local_id, ANIM_WALKING + actors.dir[actor_id]);
#endif
    }
    if (actor_dir != walk_dir) {
      walking = WALKING_STATE_TURNING;
    }
    else {
      walking = WALKING_STATE_CONTINUE;
    }
    local_actors.walking[local_id] = walking;
  }
}

/**
  * @brief Update position of the actor during walking.
  *
  * The actor is walking to the next position on a line, and the x/y updates are calculated
  * using a typical Bresenham line algorithm. The actor's accum values are updated by the calculated
  * increment values, and the walk_diff value is used to determine when to update the actor's axis
  * value.
  *
  * @param actor_id The global actor id.
  * @param local_id The local actor id matching the provided global id.
  */
static void do_step(uint8_t actor_id, uint8_t local_id)
{
#ifdef SCUMM_V3
  do_step_v3(actor_id, local_id);
#else
  uint8_t diff = local_actors.walk_diff[local_id];

  if (actors.x[actor_id] != local_actors.next_x[local_id]) {
    if ((local_actors.x_accum[local_id] += local_actors.x_inc[local_id]) >= diff) {
      actors.x[actor_id] += local_actors.walk_step_x[local_id];
      local_actors.x_accum[local_id] -= diff;
    }
  }

  if (actors.y[actor_id] != local_actors.next_y[local_id]) {
    if ((local_actors.y_accum[local_id] += local_actors.y_inc[local_id]) >= diff) {
      actors.y[actor_id] += local_actors.walk_step_y[local_id];
      local_actors.y_accum[local_id] -= diff;
    }
  }

  //debug_out("Actor a %u position: %u.%u, %u.%u diff: %u", actor_id, actors.x[actor_id], local_actors.x_accum[local_id], actors.y[actor_id], local_actors.y_accum[local_id], local_actors.walk_diff[local_id]);
#endif
}

static uint8_t is_walk_to_done(uint8_t actor_id, uint8_t local_id)
{
#ifdef SCUMM_V3
  (void)local_id;
  return actors.v3[actor_id].x == actors.v3[actor_id].dest_x &&
         actors.v3[actor_id].y == actors.v3[actor_id].dest_y;
#else
  return is_point_reached(actor_id, local_actors.walk_to_x[local_id], local_actors.walk_to_y[local_id]);
#endif
}

static uint8_t is_next_walk_to_point_reached(uint8_t actor_id, uint8_t local_id)
{
#ifdef SCUMM_V3
  return actors.v3[actor_id].x == walk_v3[local_id].next_x &&
         actors.v3[actor_id].y == walk_v3[local_id].next_y;
#else
  return is_point_reached(actor_id, local_actors.next_x[local_id], local_actors.next_y[local_id]);
#endif
}

#ifndef SCUMM_V3
static uint8_t is_point_reached(uint8_t actor_id, uint8_t x, uint8_t y)
{
#ifdef SCUMM_V3
  actor_v3_t *a = &actors.v3[actor_id];
  int16_t px = (int16_t)x << 3, py = (int16_t)y << 1;
  if ((uint8_t)(a->dest_x >> 3) == x && (uint8_t)(a->dest_y >> 1) == y) {
    px = a->dest_x;
    py = a->dest_y;
  }
  return a->x == px && a->y == py;
#else

  return (actors.x[actor_id] == x && actors.y[actor_id] == y);
#endif
}
#endif

static void stop_walking(uint8_t local_id)
{
  uint8_t actor_id   = local_actors.global_id[local_id];
  uint8_t target_dir = local_actors.target_dir[local_id];
  uint8_t walk_state = local_actors.walking[local_id];

  if (walk_state != WALKING_STATE_STOPPING && walk_state != WALKING_STATE_FINISHED) {
    local_actors.walking[local_id] = WALKING_STATE_STOPPING;
    
#ifdef SCUMM_V3
    actor_start_frame_v3(local_id, 58);
#else
    actor_start_animation(local_id, ANIM_STANDING + actors.dir[actor_id]);
#endif
    uint8_t cur_box = local_actors.cur_box[local_id];
    local_actors.target_dir[local_id]  = correct_direction(local_id, local_actors.target_dir[local_id]);
    local_actors.walk_to_box[local_id] = cur_box;
    local_actors.next_box[local_id]    = cur_box;
    local_actors.walk_to_x[local_id]   = actors.x[actor_id];
    local_actors.walk_to_y[local_id]   = actors.y[actor_id];
#ifdef SCUMM_V3
    actors.v3[actor_id].dest_x = actors.v3[actor_id].x;
    actors.v3[actor_id].dest_y = actors.v3[actor_id].y;
#endif
#ifdef SCUMM_V3
    local_actors.masking[local_id] = actor_box_mask_v3(actor_id, cur_box);
#else
    local_actors.masking[local_id]     = walkbox_get_box_masking(cur_box);
#endif
    return;
  }

  if (local_actors.walking[local_id] == WALKING_STATE_FINISHED) {
    //debug_out(" stopped");
    local_actors.walking[local_id] = WALKING_STATE_STOPPED;
    return;
  }

  if (target_dir != 0xff) {
    local_actors.walk_dir[local_id] = target_dir;
  }
  if (actors.dir[actor_id] != local_actors.walk_dir[local_id]) {
    if (!turn_to_direction(local_id, local_actors.walk_dir[local_id])) {
      local_actors.walking[local_id] = WALKING_STATE_STOPPING;
    }
    else {
      local_actors.walking[local_id] = WALKING_STATE_FINISHED;
    }
  }
  else {
    //debug_out(" stopping");
    local_actors.walking[local_id] = WALKING_STATE_FINISHED;
  }
}

#ifndef SCUMM_V3
static void calculate_next_box_point(uint8_t local_id)
{
  // no auto-restore as this functions gets inlined
  SAVE_DS
  // need to map in room data for walkbox access
  map_ds_resource(room_res_slot);

  uint8_t cur_box    = local_actors.cur_box[local_id];
  uint8_t target_box = local_actors.walk_to_box[local_id];
  uint8_t next_box   = walkbox_get_next_box(cur_box, target_box);
  
  // In case of no transition, we will be told to stay in the current box.
  // Go to the closest point to the target that we can find in the current box.
  if (next_box == cur_box) {
    uint8_t target_x = local_actors.walk_to_x[local_id];
    uint8_t target_y = local_actors.walk_to_y[local_id];

    walkbox_find_closest_box_point(cur_box, &target_x, &target_y);
    
    local_actors.walk_to_x[local_id]   = target_x;
    local_actors.next_x[local_id]      = target_x;
    local_actors.walk_to_y[local_id]   = target_y;
    local_actors.next_y[local_id]      = target_y;
    local_actors.next_box[local_id]    = cur_box;
    local_actors.walk_to_box[local_id] = cur_box;

    RESTORE_DS
    return;
  }

  uint8_t actor_id   = local_actors.global_id[local_id];
  uint8_t next_box_x = actors.x[actor_id];
  uint8_t next_box_y = actors.y[actor_id];

  //debug_out("Cur %d Next %d Target %d", cur_box, next_box, target_box);
  walkbox_find_closest_box_point(next_box, &next_box_x, &next_box_y);
  walkbox_find_closest_box_point(cur_box, &next_box_x, &next_box_y);
  //debug_out("Next box point %d, %d", next_box_x, next_box_y);
  local_actors.next_x[local_id]   = next_box_x;
  local_actors.next_y[local_id]   = next_box_y;

  // There are boxes you can't reach (either locked or no transition to them).
  // We continue walking to the transition to the next box, but then stop there
  uint8_t class = walk_box_classes[next_box];
  if ((class & WALKBOX_CLASS_BOX_LOCKED) && !((class & WALKBOX_CLASS_BOX_PLAYER_ONLY) && !vm_is_player(actor_id))) {
    local_actors.walk_to_x[local_id]   = next_box_x;
    local_actors.walk_to_y[local_id]   = next_box_y;
    local_actors.next_box[local_id]    = cur_box;
    local_actors.walk_to_box[local_id] = cur_box;
    local_actors.target_dir[local_id]  = 0xff;
  }
  else {
    // Next box is not locked
    local_actors.next_box[local_id] = next_box;
  }

  RESTORE_DS
}
#endif

/**
  * @brief Calculate the parameters needed for actor walking steps.
  *
  * This function calculates the parameters needed for actor walking steps. The function calculates
  * the step size and direction for walking to the next position. The function also calculates the
  * direction the actor should face to walk to the target position.
  *
  * V2 initializes both accumulators with the full axis delta, matching
  * Actor_v3::calcMovementFactor with the V2 unit walking speeds.
  *
  * @param local_id The local id of the actor.
  */
static void calculate_step(uint8_t local_id)
{
#ifdef SCUMM_V3
  calculate_step_v3(local_id);
#else
  uint8_t actor_id = local_actors.global_id[local_id];
  uint8_t x        = actors.x[actor_id];
  uint8_t y        = actors.y[actor_id];
  uint8_t next_x   = local_actors.next_x[local_id];
  uint8_t next_y   = local_actors.next_y[local_id];

  int8_t x_diff  = next_x - x;
  int8_t y_diff  = next_y - y;
  uint8_t abs_x_diff = abs8(x_diff);
  uint8_t abs_y_diff = abs8(y_diff);

  local_actors.x_accum[local_id]     = abs_x_diff;
  local_actors.x_inc[local_id]       = abs_x_diff;
  local_actors.y_accum[local_id]     = abs_y_diff;
  local_actors.y_inc[local_id]       = abs_y_diff;

  local_actors.walk_step_x[local_id] = x_diff < 0 ? -1 : 1;
  local_actors.walk_step_y[local_id] = y_diff < 0 ? -1 : 1;

  if (abs_x_diff < abs_y_diff) {
    local_actors.walk_dir[local_id]  = (y_diff < 0) ? FACING_BACK : FACING_FRONT;
    local_actors.walk_diff[local_id] = abs_y_diff;
  }
  else {
    local_actors.walk_dir[local_id]  = (x_diff < 0) ? FACING_LEFT : FACING_RIGHT;
    local_actors.walk_diff[local_id] = abs_x_diff;
  }

  //debug_out("Actor %d step: %ld, %ld direction: %d", actor_id, x_step, y_step, local_actors.walk_dir[actor_id]);
#endif
}

#ifdef SCUMM_V3
/* ScummVM Actor_v3::calcMovementFactor, in pixel units. Keep the
 * engine's box/leg scheduler, but use v3's axis divisors and threshold. */
static uint8_t choose_leg_v3(uint8_t local_id, uint8_t *advance_box)
{
  uint8_t id = local_actors.global_id[local_id];
  actor_v3_t *a = &actors.v3[id];
  walk_v3_t *w = &walk_v3[local_id];
  uint8_t from, next, final = local_actors.walk_to_box[local_id];
  walk_point_v3_t p2, p3;
  if (w->has_second) {
    w->next_x = w->second_x; w->next_y = w->second_y;
    local_actors.next_box[local_id] = w->gate_box;
    w->has_second = 0;
    goto ready;
  }
  from = local_actors.cur_box[local_id];
  if (from == 255 || from == final || a->ignore_boxes) {
    w->next_x = a->dest_x; w->next_y = a->dest_y;
    local_actors.next_box[local_id] = final;
    goto ready;
  }
  next = walkbox_get_next_box(from, final);
  if (next == 255 || next == from) return 0;
  if (!walkbox_gate_pixels(from, next, final, a->x, a->y, a->dest_x, a->dest_y, &p2, &p3)) return 0;
  if (p2.x != 32000 && (p2.x != a->x || p2.y != a->y)) {
    w->next_x = p2.x; w->next_y = p2.y;
    local_actors.next_box[local_id] = from;
    if (p3.x != 32000) {
      w->second_x = p3.x; w->second_y = p3.y;
      w->gate_box = next; w->has_second = 1;
    }
    goto ready;
  }
  if (p3.x != 32000 && (p3.x != a->x || p3.y != a->y)) {
    w->next_x = p3.x; w->next_y = p3.y;
    local_actors.next_box[local_id] = next;
    goto ready;
  }
  /* No intermediate gate: v3 walks straight through to the final box. */
  if (p3.x == 32000) {
    w->next_x = a->dest_x; w->next_y = a->dest_y;
    local_actors.next_box[local_id] = final;
    goto ready;
  }
  *advance_box = next;
  return WALK_LEG_ADVANCE;
ready:
  /* ScummVM's v3-only short-intermediate-leg rule (#1052) avoids
   * turning towards a gate which is already within one pixel step. */
  if ((w->next_x != a->dest_x || w->next_y != a->dest_y) &&
      abs(w->next_x - a->x) < a->speed_x && abs(w->next_y - a->y) < a->speed_y) {
    if (w->has_second) return WALK_LEG_RETRY;
    *advance_box = local_actors.next_box[local_id];
    return WALK_LEG_ADVANCE;
  }
  local_actors.next_x[local_id] = (uint8_t)(w->next_x >> 3);
  local_actors.next_y[local_id] = (uint8_t)(w->next_y >> 1);
  w->exact_next = 1;
  return WALK_LEG_READY;
}

static void calculate_step_v3(uint8_t local_id)
{
  uint8_t id = local_actors.global_id[local_id];
  actor_v3_t *a = &actors.v3[id];
  walk_v3_t *w = &walk_v3[local_id];
  int16_t dx, dy;
  uint16_t ax, ay;
  uint8_t nx = local_actors.next_x[local_id], ny = local_actors.next_y[local_id];
  if (!w->exact_next) {
  w->next_x = (int16_t)nx << 3;
  w->next_y = (int16_t)ny << 1;
  if ((uint8_t)(a->dest_x >> 3) == nx && (uint8_t)(a->dest_y >> 1) == ny) {
    w->next_x = a->dest_x;
    w->next_y = a->dest_y;
  }
  }
  dx = w->next_x - a->x;
  dy = w->next_y - a->y;
  ax = dx < 0 ? -dx : dx;
  ay = dy < 0 ? -dy : dy;
  w->threshold = 0;
  if (!a->speed_x || !a->speed_y) return;   /* no division by zero */
  w->step_x = ((ay / a->speed_y) >> 1) > ax / a->speed_x ? (uint16_t)a->speed_y + 1 : (uint16_t)a->speed_x;
  w->threshold = max(ay / a->speed_y, ax / w->step_x);
  w->dx = dx < 0 ? -(int16_t)w->step_x : (int16_t)w->step_x;
  w->dy = dy < 0 ? -(int16_t)a->speed_y : (int16_t)a->speed_y;
  w->xfrac = w->xadd = ax / w->step_x;
  w->yfrac = w->yadd = ay / a->speed_y;
  local_actors.walk_step_x[local_id] = dx < 0 ? -1 : 1;
  local_actors.walk_step_y[local_id] = dy < 0 ? -1 : 1;
  local_actors.walk_dir[local_id] = ay * 3 > ax ?
      (dy < 0 ? FACING_BACK : FACING_FRONT) : (dx < 0 ? FACING_LEFT : FACING_RIGHT);
  RAW_WALK_DIR(local_id) = local_actors.walk_dir[local_id];
}

/* Actor_v3::actorWalkStep snaps each axis when within one step before
 * advancing its accumulator, so short final legs cannot overshoot. */
static void do_step_v3(uint8_t actor_id, uint8_t local_id)
{
  actor_v3_t *a = &actors.v3[actor_id];
  walk_v3_t *w = &walk_v3[local_id];
  if (!a->speed_x || !a->speed_y) return;
  if (a->x >= w->next_x - (int16_t)w->step_x && a->x <= w->next_x + (int16_t)w->step_x) a->x = w->next_x;
  if (a->y >= w->next_y - (int16_t)a->speed_y && a->y <= w->next_y + (int16_t)a->speed_y) a->y = w->next_y;
  if (w->threshold) {
    w->xfrac += w->xadd;
    w->yfrac += w->yadd;
    if (w->xfrac >= w->threshold) {
      if (a->x != w->next_x) a->x += w->dx;
      w->xfrac -= w->threshold;
    }
    if (w->yfrac >= w->threshold) {
      if (a->y != w->next_y) a->y += w->dy;
      w->yfrac -= w->threshold;
    }
  }
  if (local_actors.cur_box[local_id] != local_actors.next_box[local_id] &&
      walkbox_contains_pixels(local_actors.next_box[local_id], a->x, a->y)) {
    local_actors.cur_box[local_id] = local_actors.next_box[local_id];
    local_actors.masking[local_id] = actor_box_mask_v3(actor_id, local_actors.cur_box[local_id]);
  }
  actors.x[actor_id] = (uint8_t)(a->x >> 3);
  actors.y[actor_id] = (uint8_t)(a->y >> 1);
#ifdef SCUMM_V4
  actor_box_scale_v4(actor_id, local_actors.cur_box[local_id]);   /* (slots go by y) */
#endif
}
#endif

static void add_local_actor(uint8_t actor_id)
{
  uint8_t local_id                   = get_free_local_id();
  actors.local_id[actor_id]          = local_id;
  local_actors.global_id[local_id]   = actor_id;
  local_actors.walking[local_id]     = WALKING_STATE_STOPPED;

  activate_costume(actor_id);
  
#ifdef SCUMM_V3
  actor_place_pixels_v3(actor_id, actors.v3[actor_id].x, actors.v3[actor_id].y);
#else
  actor_place_at(actor_id, actors.x[actor_id], actors.y[actor_id]);
#endif

  reset_animation(local_id);
}

static void remove_local_actor(uint8_t actor_id)
{
  deactivate_costume(actor_id);
  local_actors.global_id[actors.local_id[actor_id]] = 0xff;
  actors.local_id[actor_id] = 0xff;
  //debug_out("Actor %d is no longer in current room", actor_id);
}

static void reset_animation(uint8_t local_id)
{
  uint8_t global_id = local_actors.global_id[local_id];
  
  if (!actors.costume[global_id]) {
    return;
  }

  set_cel_arrays(local_id);
  cel_stopped[local_id] = 0;
  cel_anim_counter[local_id] = 0;
#ifndef SCUMM_V3
  uint8_t dir = actors.dir[global_id];
#endif

  for (uint8_t i = 0; i < CEL_LEVELS; ++i) {
    cel_level_animation[i] = 0xff;
    cel_level_cmd_offs[i]  = 0xffff;
  }
#ifdef SCUMM_V3
  actor_start_frame_v3(local_id, 56);
#else
  actor_start_animation(local_id, ANIM_STANDING   + dir);
  actor_start_animation(local_id, ANIM_HEAD       + dir);
  actor_start_animation(local_id, ANIM_MOUTH_SHUT + dir);
#endif
}

/**
  * @brief Update the walk direction of the actor.
  *
  * This function updates the local actor's walk direction if needed.
  *
  * If the actor's current walkbox forces a specific direction, the walk direction is overriden.
  * If the actor is not currently walking, the walk direction is set to the actor's current direction.
  * Otherwise the walk direction remains unchanged.
  *
  * @param local_id The local id of the actor.
  */
static void update_walk_direction(uint8_t local_id)
{
#ifdef SCUMM_V3
  /* from the leg's own direction each time: a flip (class 18 or 19) of the
   * last result would turn the actor back and forth on the spot */
  local_actors.walk_dir[local_id] = correct_direction(local_id, RAW_WALK_DIR(local_id));
#else
  local_actors.walk_dir[local_id] = correct_direction(local_id, local_actors.walk_dir[local_id]);
#endif
}

static uint8_t correct_direction(uint8_t local_id, uint8_t dir)
{
#ifdef SCUMM_V3
  uint8_t id = local_actors.global_id[local_id];
  uint8_t flags = walkbox_get_box_classes(local_actors.cur_box[local_id]);
  uint8_t state = local_actors.walking[local_id] & (uint8_t)~WALKING_STATE_RESTART;
  uint8_t moving = state == WALKING_STATE_CONTINUE || state == WALKING_STATE_TURNING;
  uint8_t flip_x = local_actors.walk_step_x[local_id] > 0;
  uint8_t flip_y = local_actors.walk_step_y[local_id] > 0;
  if (dir == 255) return dir;
  /* Actor::remapDirection: old-header class 19 X-flip, 18 Y-flip. */
  if ((flags & 8) || v3_obj_class(id, 19)) {
    if (dir == FACING_LEFT) dir = FACING_RIGHT;
    else if (dir == FACING_RIGHT) dir = FACING_LEFT;
    flip_x = !flip_x;
  }
  if ((flags & 16) || v3_obj_class(id, 18)) {
    if (dir == FACING_FRONT) dir = FACING_BACK;
    else if (dir == FACING_BACK) dir = FACING_FRONT;
    flip_y = !flip_y;
  }
  switch (flags & 7) {
    case 1: return moving ? (flip_x ? FACING_RIGHT : FACING_LEFT) :
                           (dir == FACING_RIGHT ? FACING_RIGHT : FACING_LEFT);
    case 2: return moving ? (flip_y ? FACING_FRONT : FACING_BACK) :
                           (dir == FACING_BACK ? FACING_BACK : FACING_FRONT);
    case 3: return FACING_LEFT;
    case 4: return FACING_RIGHT;
    case 5: return FACING_BACK;
    case 6: return FACING_FRONT;
  }
  return dir;
#else
  /* V2 uses the same direction tables for both games. */
  static const uint8_t quadrant_map[32] = {
    4,1,2,0,1,2,3,0, 6,1,3,0,1,2,3,0,
    7,0,3,0,1,2,3,0, 5,0,2,0,1,2,3,0
  };
  static const uint8_t moving_map[32] = {
    0,1,3,2,3,0,2,0, 0,1,3,2,1,3,1,2,
    0,1,3,2,1,0,2,2, 0,1,3,2,3,3,1,1
  };
  static const uint8_t standing_map[32] = {
    0,0,2,0,1,3,2,0, 1,1,2,0,1,3,2,0,
    2,1,2,0,1,3,2,0, 3,0,3,0,1,3,2,0
  };
  if (dir == 0xff) return dir;
#ifdef SCUMM_V3
  if (actors.v3[local_actors.global_id[local_id]].ignore_boxes ||
      local_actors.cur_box[local_id] == 0xff) return dir;
#endif
  uint8_t flags = walkbox_get_box_classes(local_actors.cur_box[local_id]) & 7;
  uint8_t state = local_actors.walking[local_id] & U8(~WALKING_STATE_RESTART);
  if (state == WALKING_STATE_TURNING || state == WALKING_STATE_CONTINUE) {
    uint8_t quadrant = local_actors.walk_step_x[local_id] < 0 ?
      (local_actors.walk_step_y[local_id] < 0 ? 3 : 2) :
      (local_actors.walk_step_y[local_id] < 0 ? 0 : 1);
    return moving_map[dir * 8 + quadrant_map[quadrant * 8 + flags]];
  }
  return standing_map[dir * 8 + flags];
#endif
}

/**
  * @brief Turn the actor to face the target direction.
  *
  * This function turns the actor to face the target direction. The function takes into account
  * the current direction of the actor and the target direction. The function will turn the actor
  * to face the target direction by either turning around or turning 90 degrees.
  *
  * @param local_id The local id of the actor.
  * @param target_dir The target direction the actor should face.
  */
static uint8_t turn_to_direction(uint8_t local_id, uint8_t target_dir)
{
  uint8_t actor_id = local_actors.global_id[local_id];

  if (target_dir == actor_invert_direction(actors.dir[actor_id])) {
    // actor is facing the opposite direction of the target direction
    // use turn to turn around by just 90 degrees
    turn(local_id);
    return 0;
  }
  else {
    // actor is facing the wrong direction, but only 90 degrees off
    actor_change_direction(local_id, target_dir);
    return 1;
  }
}

static void turn(uint8_t local_id)
{
  static const uint8_t turn_dir[4] = {FACING_FRONT, FACING_FRONT, FACING_RIGHT, FACING_LEFT};
  uint8_t actor_id = local_actors.global_id[local_id];
  uint8_t current_dir = actors.dir[actor_id];
  actor_change_direction(local_id, turn_dir[current_dir]);
}

/// @} // actor_private

//-----------------------------------------------------------------------------------------------


