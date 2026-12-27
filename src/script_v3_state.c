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
 * It starts with a mark, so an older save (zeros past its end) still loads.
 * In bank 1, with script_v3_data.c, whose data it reads directly.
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
#include "inventory.h"
#include "map.h"
#include "memory.h"
#include "resource.h"
#include "save_v3.h"
#include "platform/coco3/memmap.h"
#include "platform/coco3/actor_private_v3.h"
#include "platform/coco3/objects_v3.h"

#define MARK 0xB7

/* where a part is */
#define HERE  0          /* this bank's, or always mapped */
#define BANK2 1          /* actor_private_v3.c's */
                         /* else: a physical block, `at` from its start */

#ifdef SCUMM_V4
extern uint8_t  v3_bitvars[256];
#endif
extern uint16_t v3_locals[NUM_SCRIPT_SLOTS][16];
extern uint16_t v3_cutscene_arg[5], v3_cutscene_pc[5];
extern uint8_t  v3_cutscene_slot[5], v3_cutscene_depth, v3_cutscene_caller;
extern int8_t   v3_cursor_state;

static uint8_t loading;
static uint8_t found;                   /* the load had this part */
static uint8_t room_page[NUM_SCRIPT_SLOTS];  /* room scripts: page in the room */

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
    if (where == BANK2) {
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

static void here(void *at, uint16_t len)
{
  part(HERE, at, len);
}

static void state(void)
{
  here(v3_locals, sizeof(uint16_t) * 16 * NUM_SCRIPT_SLOTS);
  here(v3_cutscene_arg, sizeof(uint16_t) * 5);
  here(v3_cutscene_pc, sizeof(uint16_t) * 5);
  here(v3_cutscene_slot, 5);
  here(&v3_cutscene_depth, 1);
  here(&v3_cutscene_caller, 1);
#ifdef SCUMM_V4
  here(v3_bitvars, 256);
#endif
#ifdef GAME_MONKEY
  part(BLK_V4_VARS, 0, (V4_NUM_VARS - 256) * 2);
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

void v3_state_save(void)
{
  uint8_t mark = MARK, slot;
  for (slot = 0; slot < NUM_SCRIPT_SLOTS; ++slot) {
    room_page[slot] = (uint8_t)(proc_res_slot[slot] - room_res_slot);
  }
  loading = 0;
  part(HERE, &mark, 1);
  state();
}

void v3_state_load(void)
{
  uint8_t mark = 0;
  loading = 1;
  part(HERE, &mark, 1);
  found = mark == MARK;
  if (found) {
    state();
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
  actor_state_fixup(found);
}

/* Restart: what reset_game_state (vm.c) does not clear. The object table is
 * read again from the game's index. */
void v3_state_reset(void)
{
#ifdef SCUMM_V4
  memset(v3_bitvars, 0, 256);
#endif
  v3_cutscene_depth = 0;
  v3_cutscene_caller = 0;
  v3_cursor_state = 0;
  v3_names_reset();                  /* (the rest is in any bank's reach) */
}
