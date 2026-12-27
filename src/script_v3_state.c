/* SPUTM-CoCo - the rest of a SCUMM v3 or v4 saved game (ScummVM saveload.cpp,
 * saveLoadWithSerializer). vm.c writes what v2 has: vm_state (globals 0-255,
 * the object mirror, script slots, verbs), inventory, actors, locked
 * resources, palettes, box classes and new names. Here, after those:
 *
 *   - the scripts' locals, the cutscene stack, v4's bit variables
 *   - the object table (classes, owner, state), v4's variables 256-799
 *   - the strings and the verbs' names (their pointers mean nothing later)
 *   - the actors on screen: costume frames and walk in progress
 *   - the sentence stack, userput, the cursor's and the interface's state
 *
 *   - the room's colours, screen(top, bottom), moved objects, box scales,
 *     the camera's target and the sound playing
 *
 * It starts with a mark, so an older save (zeros past its end) still loads.
 * In bank 4, or Monkey's bank 5.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "vm.h"
#include "actor.h"
#include "diskio.h"
#include "gfx.h"
#include "inventory.h"
#include "map.h"
#include "memory.h"
#include "resource.h"
#include "sound.h"
#include "walk_box.h"
#include "save_v3.h"
#include "platform/coco3/memmap.h"
#include "platform/coco3/actor_private_v3.h"
#include "platform/coco3/objects_v3.h"
#include "platform/coco3/platform.h"

#define MARK      0xB7
#define MARK_ROOM 0xB8
/* what is written now: v3_slot follows the rest (the sampler's always did;
 * the others' games saved before that have none) */
#ifdef GAME_PASS
#define MARK_ROOM_NOW MARK_ROOM
#else
#define MARK_ROOM_NOW 0xB9
static uint8_t slots_kept;
#endif

/* where a part is */
#define HERE  0          /* this bank's, or always mapped */
#define BANK1 1          /* script_v3_data.c's */
#define BANK2 2          /* actor_private_v3.c's */
                         /* else: a physical block, `at` from its start */

extern int8_t  v3_cursor_state;
extern uint8_t  num_objects;             /* vm.c: the room's */
extern uint16_t camera_target;           /* vm.c: where a pan is going */
extern uint8_t pal_src[16];             /* platform.c: the room's colours */

static uint8_t loading;
static uint8_t found;                   /* the load had this part */
static uint8_t found_room;              /*  and the room's */
static uint8_t room_page[NUM_SCRIPT_SLOTS];  /* room scripts: page in the room */
/* What the room holds that loading it again would undo */
static uint8_t object_pos[MAX_OBJECTS * 2];  /* drawObject moves them */
static uint8_t sound;
#ifdef SCUMM_V4
static v4_scale_slot scales[V4_SCALE_SLOTS];
#endif

/* n bytes of a part, written or read through the stack: the disk code is in
 * another bank, and message_buffer holds the box classes during a load. */
static void part(uint8_t where, void *at, uint16_t len)
{
  uint8_t buf[32];
  uint8_t *p = (uint8_t *)at;
  uint8_t *q, *to, *from;
  uint8_t n, old;

  for (; len; len -= n, p += n) {
    n = len < sizeof buf ? (uint8_t)len : (uint8_t)sizeof buf;
    if (loading) {
      diskio_read(buf, n);
    }
    q = p;
    old = (uint8_t)(MAP_MMU(SLOT_DATA0) & 0x3F);
    if (where > BANK2) {                   /* into the data window, slot 4 */
      MAP_MMU(SLOT_DATA0) = where;
      q = (uint8_t *)0x8000 + (uint16_t)p;
    }
    to = buf;
    from = q;
    if (loading) {
      to = q;
      from = buf;
    }
    if (where == BANK1) {
      script_state_copy(to, from, n);
    }
    else if (where == BANK2) {
      actor_state_copy(to, from, n);
    }
    else {
      memcpy(to, from, n);
    }
    MAP_MMU(SLOT_DATA0) = old;
    if (!loading) {
      diskio_write((uint8_t __huge *)buf, n);
    }
  }
}

/* The positions of the room's objects, between their headers (in the room's
 * pages) and object_pos. */
static void objects(uint8_t put)
{
  uint8_t i;
  struct object_code *o;
  SAVE_DS_AUTO_RESTORE

  for (i = 0; i < num_objects; ++i) {
    map_ds_resource(obj_page[i]);
    o = (struct object_code *)NEAR_U8_PTR(RES_MAPPED + obj_offset[i]);
    if (put) {
      o->pos_x = object_pos[2 * i];
      o->pos_y_and_parent_state = object_pos[2 * i + 1];
    }
    else {
      object_pos[2 * i] = o->pos_x;
      object_pos[2 * i + 1] = o->pos_y_and_parent_state;
    }
  }
}

static void here(void *at, uint16_t len)
{
  part(HERE, at, len);
}

static void state(void)
{
  part(BANK1, script_state_at(0), sizeof(uint16_t) * 16 * NUM_SCRIPT_SLOTS);
  part(BANK1, script_state_at(1), sizeof(uint16_t) * 5);
  part(BANK1, script_state_at(2), sizeof(uint16_t) * 5);
  part(BANK1, script_state_at(3), 5);
  part(BANK1, script_state_at(4), 1);
  part(BANK1, script_state_at(5), 1);
#ifdef SCUMM_V4
  part(BANK1, script_state_at(6), 256);
#endif
#ifdef GAME_MONKEY
  part(BLK_V4_VARS, (void *)V4_VARS_AT, (V4_NUM_VARS - 256) * 2);
#endif
  part(BLK_V3_OBJECTS, 0, V3_NUM_OBJECTS * 4);
  here(room_page, sizeof room_page);
  here(&v3_cursor_state, 1);
  here(&local_actors, sizeof local_actors);
  part(BANK2, actor_state_at(0), sizeof(walk_v3_t) * MAX_LOCAL_ACTORS);
  part(BANK2, actor_state_at(1), sizeof(uint16_t) * MAX_LOCAL_ACTORS);
  part(BANK2, actor_state_at(2), sizeof(uint16_t) * MAX_LOCAL_ACTORS);
  v3_names_io(loading);                  /* strings and verbs' names */
}

/* What the room holds, after a mark of its own (a game saved before it was
 * kept has the part above only). */
static void room_state(void)
{
  here(object_pos, sizeof object_pos);
  here(pal_src, 16);
  here(&v3_screen_top, 1);
  here(&v3_screen_bottom, 1);
  here(&camera_target, sizeof camera_target);
  here(&camera_state, 1);
  here(&sound, 1);
#ifdef SCUMM_V4
  here(scales, sizeof scales);
#endif
#ifndef GAME_PASS
  if (slots_kept)
#endif
  here(v3_slot, sizeof v3_slot);
}

void v3_state_save(void)
{
  uint8_t mark = MARK, slot;
  for (slot = 0; slot < NUM_SCRIPT_SLOTS; ++slot) {
    room_page[slot] = (uint8_t)(proc_res_slot[slot] - room_res_slot);
  }
  objects(0);
#ifdef SCUMM_V4
  memcpy(scales, walk_scale_slots, sizeof scales);
#endif
  sound = sound_coco_playing();
  loading = 0;
  part(HERE, &mark, 1);
  state();
  mark = MARK_ROOM_NOW;
  part(HERE, &mark, 1);
#ifndef GAME_PASS
  slots_kept = 1;
#endif
  room_state();
}

void v3_state_load(void)
{
  uint8_t mark = 0;
  loading = 1;
  part(HERE, &mark, 1);
  found = mark == MARK;
  if (found) {
    state();
    part(HERE, &mark, 1);
  }
#ifdef GAME_PASS
  found_room = found && mark == MARK_ROOM;
#else
  found_room = found && (mark == MARK_ROOM || mark == MARK_ROOM_NOW);
  slots_kept = mark == MARK_ROOM_NOW;
#endif
  if (found_room) {
    room_state();
  }
}

void v3_state_fixup(void)
{
  uint8_t i;

  if (found) {
    for (i = 0; i < NUM_SCRIPT_SLOTS; ++i) {   /* room and object scripts */
      if ((vm_state.proc_state[i] & 7) != PROC_STATE_FREE &&
          !(vm_state.proc_type[i] & PROC_TYPE_GLOBAL)) {
        proc_res_slot[i] = (uint8_t)(room_res_slot + room_page[i]);
      }
    }
  }
  if (found_room) {
    objects(1);
#ifdef SCUMM_V4
    memcpy(walk_scale_slots, scales, sizeof scales);
#endif
    for (i = 0; i < 16; ++i) {
      platform_room_colour(i, pal_src[i]);
    }
    gfx_set_screen(v3_screen_top, v3_screen_bottom);
    if (sound != SOUND_NONE) {
      sound_coco_resume(sound);
    }
  }
  actor_state_fixup(found);
}

/* Restart: what reset_game_state (vm.c) does not clear. The object table is
 * read again from the game's index. */
void v3_state_reset(void)
{
  script_state_reset();
  v3_cursor_state = 0;
  v3_names_reset();                  /* (the rest is in any bank's reach) */
  platform_reset_colours();          /* (setPalColor's) */
}
