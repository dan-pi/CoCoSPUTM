/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* v3 actor working state: bank 2 only (the per-level scratch is in
 * actor_level_v3.c, in fixed data). Public actor state stays fixed. */
#include "actor_private_v3.h"
#include "resource.h"
#include "vm.h"
#include <string.h>
uint8_t cel_arrays_cur_actor;
uint8_t *cel_level_animation, *cel_level_first_cmd_offs, *cel_level_num_cmd_offs;
uint16_t *cel_level_cmd_offs;
walk_v3_t walk_v3[MAX_LOCAL_ACTORS];
uint8_t cached_order[MAX_LOCAL_ACTORS], cached_count;
int16_t cached_y[MAX_LOCAL_ACTORS];

/* A saved game's walk and animation state is this bank's (script_v3_state.c
 * runs in bank 1). */
void actor_state_copy(uint8_t *to, const uint8_t *from, uint8_t n)
{
  memcpy(to, from, n);
}

/* walk_v3, cel_stopped, cel_anim_counter (bank 2 data: another bank may not
 * name it). */
uint8_t *actor_state_at(uint8_t which)
{
  return which == 0 ? (uint8_t *)walk_v3 :
         which == 1 ? (uint8_t *)cel_stopped : (uint8_t *)cel_anim_counter;
}

/* After a load: the costumes of the actors on screen, at their new pages. A
 * game saved before local_actors was kept: put the room's actors back. */
void actor_state_fixup(uint8_t kept)
{
  uint8_t i, id;
  res_page_t page;      /* (Monkey's costumes: past the heap's 256) */
  if (kept) {
    for (i = 0; i < MAX_LOCAL_ACTORS; ++i) {
      id = local_actors.global_id[i];
      if (id != 0xff && actors.costume[id]) {
        page = res_provide_page(RES_TYPE_COSTUME, actors.costume[id], 0);
        res_activate_costume(page);
        local_actors.res_slot[i] = page;
      }
    }
    vm_change_ui_flags((uint8_t)(UI_FLAGS_APPLY_INTERFACE |
        (ui_state & (UI_FLAGS_ENABLE_INVENTORY | UI_FLAGS_ENABLE_SENTENCE | UI_FLAGS_ENABLE_VERBS))));
    vm_update_actors();
  }
  else {
    for (i = 0; i < NUM_ACTORS; ++i) {
      actors.local_id[i] = 0xff;
    }
    actor_new_room();
  }
}
