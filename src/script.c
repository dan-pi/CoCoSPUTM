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

#include "script.h"
#ifdef HAS_PICVERBS
#include "v3_picverbs.h"
#endif
#include "actor.h"
#include "error.h"
#include "gfx.h"
#include "inventory.h"
#include "map.h"
#include "memory.h"
#include "resource.h"
#include "sound_mod.h"
#include "sound_sid.h"
#include "util.h"
#include "vm.h"
// read straight from vm_state: a call into vm.c's bank for every opcode costs
// two bank switches each time (CoCo)
#define vm_get_active_proc_state_and_flags() (vm_state.proc_state[active_script_slot])
#include "walk_box.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

//----------------------------------------------------------------------

#ifdef DEBUG_SCRIPTS
#define debug_scr(...) debug_out(__VA_ARGS__)
#else
#define debug_scr(...)
#endif

// private functions
static uint8_t run_active_slot(void);
static uint8_t run_slot_stacked(uint8_t slot);
static void run_script_first_time(uint8_t slot);
static uint8_t find_free_script_slot(void);
static void reset_script_slot(uint8_t slot, uint8_t type, uint16_t script_or_object_id, uint8_t res_slot, uint16_t offset);
static uint8_t find_matching_running_script(uint8_t type_mask, uint8_t type_match, uint16_t script_or_object_id);
static void debug_header();
/* The v3 handlers are not static: the opcode table (script_ops_v3.h) is
 * assembly and names them. HS_LOOM / HS_INDY are the two games' own. */
#ifdef SCUMM_V3
#define HSTATIC
#ifdef GAME_LOOM
#define HS_LOOM
#define HS_INDY static
#else
#define HS_LOOM static
#define HS_INDY
#endif
#else
#define HSTATIC static
#define HS_LOOM static
#define HS_INDY static
#endif
static void exec_opcode(uint8_t opcode);
uint8_t read_byte(void);            /* script_asm.asm */
static void say_line_with_actor(uint8_t actor_id);
static char *message_dest(void);
static void say_line_finish(uint8_t actor_id, char last_char);

/* Variable references: v2 a byte (a global variable); v3 a word, as
 * ScummVM's ScummEngine_v3 reads them: bit 15 a bit variable, bit 14 one of
 * the script's local variables, bit 13 indexed (another word follows),
 * else a global variable. */
#ifdef SCUMM_V3
typedef uint16_t varref_t;
static varref_t read_varref(void);
static uint16_t v3_read_var(varref_t ref);
static void v3_write_var(varref_t ref, uint16_t value);
#define READ_VAR(r)     v3_read_var(r)
#define READ_VAR8(r)    ((uint8_t)v3_read_var(r))
#define WRITE_VAR(r, v) v3_write_var((r), (v))
#define READ_VAR_DIRECT(r) v3_read_var(r)
/* (in script_v3_data.c: kept in bank 1 with this file, out of the fixed
 *  data window that the v2 engines fill) */
#ifdef SCUMM_V4
extern uint8_t  v3_bitvars[256];                  /* 2,048 bit variables */
#endif
extern uint16_t v3_locals[NUM_SCRIPT_SLOTS][16];  /* each script's locals */
extern uint16_t v3_args[16];                      /* a call's arguments, */
extern uint8_t  v3_cutscene_depth;
extern uint8_t  v3_cutscene_caller;
static uint8_t  v3_args_n;                        /*  for its locals */
static void v3_take_args(uint8_t slot);
static uint8_t v3_ego_placed;   /* a script placed the character (loadRoomWithEgo) */
static uint8_t sentence_busy_v3(void);
#else
typedef uint8_t varref_t;
#define read_varref()   read_byte()
#define READ_VAR(r)     vm_read_var(r)
#define READ_VAR8(r)    vm_read_var8(r)
#define WRITE_VAR(r, v) vm_write_var((r), (v))
#define READ_VAR_DIRECT(r) VAR_DIRECT(r)
#endif
uint16_t read_word(void);
static uint32_t read_24bits(void);
uint8_t resolve_next_param8(void);
uint16_t resolve_next_param16(void);
static void read_null_terminated_string(char *dest);
#ifndef GAME_MM
static char read_encoded_string_null_terminated(char *dest);
#endif
static void jump_if_or_if_not_class_set(uint8_t class);

HSTATIC void stop_or_break(void);
#ifndef SCUMM_V3
static void put_actor(void);
#endif
HSTATIC void start_music(void);
HSTATIC void actor_room(void);
#ifndef SCUMM_V3
static void jump_if_greater(void);
#endif
HSTATIC void draw_object(void);
HSTATIC void assign_array(void);
HSTATIC void jump_if_equal(void);
HSTATIC void face_towards(void);
#ifndef SCUMM_V3
static void assign_variable_indirect(void);
#endif
static void set_preposition(void);
#ifndef SCUMM_V3
static void state_of(void);
#endif
static void resource_cmd(void);
HSTATIC void walk_to_actor(void);
HSTATIC void put_actor_at_object(void);
HSTATIC void owner_of(void);
#ifndef SCUMM_V3
static void do_animation(void);
#endif
#ifndef SCUMM_V3
static void camera_pan_to(void);
#endif
#ifndef SCUMM_V3
static void actor_ops(void);
#endif
static void say_line(void);
static void find_actor(void);
HSTATIC void random_number(void);
static void set_or_clear_untouchable(void);
static void jump_or_restart(void);
HSTATIC void do_sentence(void);
HSTATIC void assign_variable(void);
static void assign_bit_variable(void);
HSTATIC void start_sound(void);
#ifndef SCUMM_V3
static void jump_if_not_class_of(void);
#endif
#ifndef SCUMM_V3
static void walk_to(void);
#endif
HSTATIC void savegame_operation(void);
HSTATIC void actor_y(void);
static void come_out_door(void);
HSTATIC void jump_if_or_if_not_equal_zero(void);
HSTATIC void set_owner_of(void);
static void sleep_for_variable(void);
static void blank_else_draw_sentence(void);
#ifndef SCUMM_V3
static void put_actor_in_room(void);
#endif
HSTATIC void subtract(void);
HS_INDY void wait_for_actor(void);
HSTATIC void stop_sound(void);
static void actor_elevation(void);
HSTATIC void get_actor_elevation(void);
HSTATIC void get_actor_facing(void);
static void jump_if_or_if_not_untouchable(void);
static void jump_if_or_if_not_pickupable(void);
HSTATIC void add(void);
#ifndef SCUMM_V3
static void sleep_for_or_wait_for_message(void);
#endif
static void jump_if_or_if_not_locked(void);
HSTATIC void set_box(void);
static void assign_from_bit_variable(void);
#ifndef SCUMM_V3
static void camera_at(void);
#endif
static void update_room(void);
HSTATIC void proximity(void);
static void get_object_at_position(void);
HSTATIC void walk_to_object(void);
static void set_or_clear_pickupable(void);
#ifndef SCUMM_V3
static void jump_if_smaller(void);
#endif
#ifndef SCUMM_V3
static void cut_scene(void);
#endif
HSTATIC void start_script(void);
static uint8_t current_script_is(uint8_t script_id);
HSTATIC void actor_x(void);
#ifndef SCUMM_V3
static void jump_if_smaller_or_equal(void);
#endif
HSTATIC void increment_or_decrement(void);
HSTATIC void jump_if_not_equal(void);
#ifndef SCUMM_V3
static void chain_script(void);
#endif
HSTATIC void wait_for_sentence_else_psuedo_room(void);
static void jump_if_object_active_or_not_active(void);
HSTATIC void pick_up_object(void);
HSTATIC void camera_follows_actor(void);
HSTATIC void new_name_of(void);
HSTATIC void actor_moving(void);
#ifndef SCUMM_V3
static void begin_override_or_say_line_selected_actor(void);
#endif
static void begin_override(void);
static void cursor(void);
HSTATIC void stop_script(void);
HSTATIC void closest_actor(void);
static void lock_or_unlock(void);
HSTATIC void script_running(void);
#ifndef SCUMM_V3
static void preposition(void);
#endif
static void no_operation(void);
HSTATIC void lights(void);
HSTATIC void actor_costume(void);
HS_INDY void current_room(void);
#ifndef SCUMM_V3
static void jump_if_greater_or_equal(void);
#endif
#ifndef SCUMM_V3
static void verb(void);
#endif
HSTATIC void sound_running(void);
HSTATIC void actor_box(void);
#ifndef SCUMM_V3
static void add_or_sub_var_indirect(void);
#endif
HSTATIC void unimplemented_opcode(void);
void script_run_ops(uint8_t *valid, uint8_t *state);

//----------------------------------------------------------------------


// private zeropage variables
uint8_t __attribute__((zpage)) parallel_script_count;
/* (not static: script_asm.asm) */
uint8_t __attribute__((zpage)) opcode;
uint8_t __attribute__((zpage)) param_mask;
uint8_t * __attribute__((zpage)) pc;
#ifdef PERF_STATS
extern uint16_t perf_ops;
#endif

//----------------------------------------------------------------------


// private variables
#ifndef SCUMM_V3
void (*opcode_jump_table[128])(void);
#endif
uint8_t break_script = 0;

/* Live call frames are invalidated on stop/reuse/load. Unlike a wrapping
 * generation counter, this also handles arbitrarily repeated same-slot starts. */
struct script_frame {
  struct script_frame *previous;
  uint8_t slot;
  uint8_t valid;
};
static struct script_frame *script_frames;

static void invalidate_script_frames(uint8_t slot)
{
  struct script_frame *frame;
  for (frame = script_frames; frame; frame = frame->previous) {
    if (frame->slot == slot) frame->valid = 0;
  }
}

void script_restore_context(void)
{
  struct script_frame *frame;
  uint8_t slot;
  for (frame = script_frames; frame; frame = frame->previous) frame->valid = 0;
  for (slot = 0; slot < NUM_SCRIPT_SLOTS; ++slot) {
#ifdef SCUMM_V3
    /* Older V3 saves may have a frozen bit without a stored depth. */
    if ((vm_state.proc_state[slot] & PROC_FLAGS_FROZEN) &&
        !(vm_state.proc_state[slot] & PROC_FLAGS_V3_FREEZE_COUNT)) {
      vm_state.proc_state[slot] |= PROC_FLAGS_V3_FREEZE_STEP;
    }
#else
    /* Old Zak saves can carry the retired per-cycle reuse flag. */
    vm_state.proc_state[slot] &= U8(~0x40);
#endif
  }
}

void script_prepare_save(void)
{
#ifdef GAME_MM
  uint8_t slot, count = 0;
  /* Keep old serialized fields populated for legacy MM saves/readers. */
  memset(vm_state.proc_slot_table, 0xff, sizeof(vm_state.proc_slot_table));
  memset(vm_state.proc_parent, 0xff, sizeof(vm_state.proc_parent));
  for (slot = 0; slot < NUM_SCRIPT_SLOTS; ++slot) {
    if ((vm_state.proc_state[slot] & 7) != PROC_STATE_FREE)
      vm_state.proc_slot_table[count++] = slot;
  }
  vm_state.num_active_proc_slots = count;
#endif
}

void script_run_cycle(void)
{
  uint8_t slot;
  active_script_slot = 0xff;
  /* V0-V2 do not suppress didexec: a newly started higher slot may run
   * immediately and again when the scan reaches it, as in ScummVM. From V3
   * a script that has run this cycle (when it was started) waits. */
  for (slot = 0; slot < NUM_SCRIPT_SLOTS; ++slot) {
    if (vm_state.proc_state[slot] == PROC_STATE_RUNNING
#ifdef SCUMM_V3
        && !(vm_state.proc_type[slot] & PROC_TYPE_DIDEXEC)
#endif
        )
      script_execute_slot(slot);
    if (vm_flags & VM_FLAGS_RESET_LOADED_GAME) break;
  }
  active_script_slot = 0xff;
}
#ifdef DEBUG_SCRIPTS
  uint16_t active_script_id;
#endif


//----------------------------------------------------------------------

/**
  * @defgroup script_init Script Init Functions
  * @{
  */

/**
  * @brief Initializes the script module.
  * 
  * Initializes the opcode jump table with the corresponding function
  * pointers for each opcode.
  *
  * Code section: code_init
  */
#ifdef SCUMM_V3
#include "script_ops_v3.h"
#endif

void script_init(void)
{
#ifdef SCUMM_V3
  v3_cutscene_depth = 0;
  v3_args_n = 0;
  v3_userput = 1;               /* until a script says otherwise */
  v3_text_init();
#endif
#ifndef GAME_MM
  // script module lives in bank0 at CS window, make it visible by unmapping CS
  UNMAP_CS

#endif
#ifndef SCUMM_V3
  for (uint8_t i = 0; i < 128; i++) {
    opcode_jump_table[i] = &unimplemented_opcode;
  }
#include "script_ops_v2.h"
#endif
}

/// @} // script_init

//----------------------------------------------------------------------

/**
  * @defgroup script_public Script Public Functions
  * @{
  */

void script_schedule_init_script(void)
{
  uint8_t page = res_provide(RES_TYPE_SCRIPT, 1, 0);
  res_activate_slot(page);
  reset_script_slot(0, PROC_TYPE_GLOBAL, 1, page, V3_GLOBAL_CODE);
}

uint8_t script_execute_slot(uint8_t slot)
{
  uint8_t save_active_script_slot = active_script_slot;
  uint8_t result;

  active_script_slot = slot;
#ifdef SCUMM_V3
  vm_state.proc_type[slot] |= PROC_TYPE_DIDEXEC;
#endif

  if (parallel_script_count == 0) {
    // top-level script
    //debug_out("  executing top-level script slot %d", slot);
    result = run_active_slot();
  }
  else {
    // script execution from within another script
    // need to stack the current script state
    //debug_out("  executing child script slot %d", slot);
    result = run_slot_stacked(active_script_slot);
  }

  active_script_slot = save_active_script_slot;

  return result;
}

uint16_t script_get_current_pc(void)
{
  return (uint16_t)(pc - NEAR_U8_PTR(RES_MAPPED));
}

void script_break(void)
{
  break_script = 1;
}

/**
  * @brief Starts a global script
  * 
  * The script with the given id is added to a free process slot and marked with state
  * PROC_STATE_RUNNING. The script will start execution immediately.
  *
  * @param script_id 
  *
  * Code section: code_script
  */
#ifdef SCUMM_V4
#include "v4_room.h"
#endif

#ifdef SCUMM_V3
/* The table follows the room header, its objects' offsets and its sound and
 * script lists: (id, offset low, offset high) until a zero id (ScummVM
 * room.cpp; tools/coco3/v3data.py room_scripts). */
uint16_t script_local_offset(uint8_t script_id)
{
#ifdef SCUMM_V4
  /* each local script is its own "LS" block in the room */
  uint16_t o = v4_room_block('L', 'S', script_id);
  if (!o) fatal_error(ERR_RESOURCE_NOT_FOUND);
  return (uint16_t)(o + V4_LS_CODE);
#else
  SAVE_DS_AUTO_RESTORE
  uint8_t *room, *p;
  map_ds_resource(room_res_slot);
  room = NEAR_U8_PTR(RES_MAPPED);
  p = room + 29 + (uint16_t)room[20] * 4 + room[23] + room[24];
  for (; *p; p += 3) {
    if (*p == script_id) return (uint16_t)(p[1] | ((uint16_t)p[2] << 8));
  }
  fatal_error(ERR_RESOURCE_NOT_FOUND);
  return 0;
#endif
}

static uint8_t script_start_flags(uint8_t script_id, uint8_t flags)
{
  uint8_t slot, page, type = PROC_TYPE_GLOBAL;
  uint16_t offset = V3_GLOBAL_CODE;
  if (!script_id) return 0xff;
  if (!(flags & 0x40)) script_stop(script_id);
  if (flags & 0x20) type |= PROC_TYPE_FREEZE_RESISTANT;
  if (flags & 0x40) type |= PROC_TYPE_RECURSIVE;
  slot = find_free_script_slot();
  if (script_id >= V3_FIRST_LOCAL_SCRIPT) {
    offset = script_local_offset(script_id);
    type |= PROC_TYPE_LOCAL;
    page = room_res_slot + MSB(offset);
    offset = LSB(offset);
  }
  else {
    page = res_provide(RES_TYPE_SCRIPT, script_id, 0);
    res_activate_slot(page);
  }
  reset_script_slot(slot, type, script_id, page, offset);
  run_script_first_time(slot);
  return slot;
}
#endif

#ifdef SCUMM_V3
/* ScummVM runScript(script, 0, 0, args) with three arguments: the verb,
 * sentence and input scripts get theirs this way. */
void script_start_args_v3(uint8_t script_id, uint16_t a, uint16_t b, uint16_t c)
{
  v3_args[0] = a;
  v3_args[1] = b;
  v3_args[2] = c;
  v3_args_n  = 3;
  script_start_flags(script_id, 0);
  v3_args_n  = 0;
}
#endif

uint8_t script_start(uint8_t script_id)
{
#ifdef SCUMM_V3
  return script_start_flags(script_id, 0);
#else
  uint8_t slot, page;
  if (!script_id) return 0xff;
  script_stop(script_id);
  slot = find_free_script_slot();
  page = res_provide(RES_TYPE_SCRIPT, script_id, 0);
  res_activate_slot(page);
  reset_script_slot(slot, PROC_TYPE_GLOBAL, script_id, page, V3_GLOBAL_CODE);
  run_script_first_time(slot);
  return slot;
#endif
}

/**
 * @brief Starts a room entry/exit script
 * 
 * @param room_script_offset Offset of the script relative to the start of the room resource
 */
void script_execute_room_script(uint16_t room_script_offset)
{
  //debug_out("Starting room entry/exit script at offset %x", room_script_offset);

  uint8_t  res_slot = room_res_slot + MSB(room_script_offset);
  uint16_t offset   = LSB(room_script_offset);

  uint8_t script_slot = find_free_script_slot();

  reset_script_slot(script_slot, 0 /*type*/, 0xffff /*script_id*/, res_slot, offset);
  run_script_first_time(script_slot);
}

void script_execute_object_script(uint8_t verb, uint16_t global_object_id, uint8_t background)
{
  SAVE_DS_AUTO_RESTORE

  uint8_t  is_inventory;
  uint8_t  type;
  uint8_t  script_slot;
  uint16_t script_offset;
  uint8_t  res_slot;
  uint8_t  id = vm_get_local_object_id(global_object_id);
#ifdef SCUMM_V4
  /* (something carried is not the room's any more, in the room it is from too:
   * the script of the page that shows the recipe outlives the cabin's) */
  if (id != 0xff && (vm_state.global_game_objects[global_object_id] & 0x0f) != 15 &&
      inv_object_available(global_object_id)) {
    id = 0xff;
  }
#endif
  if (id != 0xff) {
    is_inventory  = 0;
    type          = 0;
    res_slot      = obj_page[id];
    script_offset = obj_offset[id];
  }
  else {
    id = inv_get_position_by_id(global_object_id);
    if (id != 0xff) {
      is_inventory  = 1;
      type          = PROC_TYPE_INVENTORY;
      res_slot      = 0;
      script_offset = (uint16_t)vm_state.inv_objects[id] - HEAP;
    }
    else {
      // object not in room or inventory
      return;
    }
  }

  verb_offset_t verb_offset = vm_get_room_object_script_offset(verb, id, is_inventory);
  if (verb_offset == 0) {
    return;
  }
  script_offset += verb_offset;

  if (background) {
    type |= PROC_TYPE_BACKGROUND;
  }
  if (verb < 250) {
    type |= PROC_TYPE_REGULAR_VERB;
  }

  // check if script is already running (match either room or inventory script)
  uint8_t mask  = PROC_TYPE_GLOBAL| PROC_TYPE_BACKGROUND | PROC_TYPE_REGULAR_VERB;
  uint8_t match = type & (PROC_TYPE_BACKGROUND | PROC_TYPE_REGULAR_VERB);
  script_slot = find_matching_running_script(mask, match, global_object_id);
  if (script_slot != 0xff) {
    /* V2 restarts a matching object invocation in its physical slot. */
    script_stop_slot(script_slot);
  }
  else {
    script_slot = find_free_script_slot();
  }
  reset_script_slot(script_slot, type, global_object_id, res_slot, script_offset);

  run_script_first_time(script_slot);
}

/**
  * @brief Stops the script in the specified script slot
  * 
  * Deactivates the script and sets the process state to PROC_STATE_FREE.
  * The associated script resource is deactivated and thus marked free to override if needed.
  *
  * @param script_id The id of the script to stop
  *
  * Code section: code_script
  */
void script_stop_slot(uint8_t slot)
{
  invalidate_script_frames(slot);
  if ((vm_state.proc_state[slot] & 7) == PROC_STATE_FREE) return;
  vm_state.proc_state[slot] = PROC_STATE_FREE;
  if (!script_is_room_object_script(slot) && !SCRIPT_IS_LOCAL(slot))
    res_deactivate_slot(proc_res_slot[slot]);   /* (not if another copy runs) */
}

void script_stop(uint8_t script_id)
{
  uint8_t slot;
  if (!script_id) return;
  for (slot = 0; slot < NUM_SCRIPT_SLOTS; ++slot) {
    if ((vm_state.proc_state[slot] & 7) != PROC_STATE_FREE &&
        (vm_state.proc_type[slot] & PROC_TYPE_GLOBAL) &&
        vm_state.proc_script_or_object_id[slot] == script_id)
      script_stop_slot(slot);
  }
}

uint8_t script_is_room_object_script(uint8_t slot)
{
  return (vm_state.proc_type[slot] & PROC_TYPE_GLOBAL) == 0;
}


/**
  * @brief Executes the function for the given opcode.
  *
  * We are not doing this code inline but as a separate function
  * because the compiler would otherwise not know about the clobbering
  * of registers (including zp registers) by the called function.
  * Placing the function in section code will make sure that it
  * is not inlined by functions in other sections, like code_script.
  * 
  * The highest bit of the opcode is ignored, so opcodes 128-255 are
  * jumping to the same function as opcodes 0-127.
  *
  * @param opcode The opcode to be called (0-127).
  *
  * Code section: code
  */
 //__attribute__((section("code")))
void exec_opcode(uint8_t opcode)
{
#ifdef SCUMM_V3
  call_v3_op(opcode & 0x7f);
#else
#ifdef SCUMM_V3
  call_v3_op(opcode & 0x7f);
#else
  opcode_jump_table[opcode & 0x7f]();
#endif
#endif
}


/**
  * @brief Runs the next script cycle of the currently active script slot.
  *
  * The script is run from the current pc until the script's state is not PROC_STATE_RUNNING.
  * 
  * Code section: code_script
  */
static uint8_t run_active_slot(void)
{
  struct script_frame frame;
  uint8_t result;
  if (parallel_script_count == SCRIPT_MAX_NESTING) fatal_error(ERR_SCRIPT_RECURSION);
  ++parallel_script_count;
  frame.previous = script_frames;
  frame.slot = active_script_slot;
  frame.valid = 1;
  script_frames = &frame;
  break_script = 0;
  SAVE_DS_AUTO_RESTORE
  if (vm_state.proc_type[frame.slot] & PROC_TYPE_INVENTORY) {
    UNMAP_DS
  }
  else {
    map_ds_resource(proc_res_slot[frame.slot]);
  }
  pc = NEAR_U8_PTR(RES_MAPPED) + vm_state.proc_pc[frame.slot];
  /* A frozen ancestor may finish its nested call until its next break;
   * only top-level scheduling excludes frozen scripts in V2. */
#if !defined(SCUMM_V3) && !defined(PERF_STATS)
  script_run_ops(&frame.valid, &vm_state.proc_state[frame.slot]);   /* script_asm.asm */
#else
  while (frame.valid &&
         (vm_state.proc_state[frame.slot] & U8(~PROC_FLAGS_FROZEN)) == PROC_STATE_RUNNING &&
         !break_script) {
    opcode = *pc++;                     /* (inline: no call a byte) */
#ifdef PERF_STATS
    ++perf_ops;
#endif
    param_mask = 0x80;
#ifdef SCUMM_V3
    call_v3_op(opcode & 0x7f);
#else
#ifdef SCUMM_V3
    call_v3_op(opcode & 0x7f);
#else
    opcode_jump_table[opcode & 0x7f]();
#endif
#endif
  }
#endif
  result = frame.valid ? vm_state.proc_state[frame.slot] : PROC_STATE_FREE;
  if (frame.valid && (result & 7) != PROC_STATE_FREE)
    vm_state.proc_pc[frame.slot] = (uint16_t)(pc - NEAR_U8_PTR(RES_MAPPED));
  script_frames = frame.previous;
  --parallel_script_count;
  return result;
}

static uint8_t run_slot_stacked(uint8_t slot)
{
  uint8_t  stack_opcode       = opcode;
  uint8_t  stack_param_mask   = param_mask;
  uint8_t *stack_pc           = pc;
  uint8_t  stack_break_script = break_script;
  uint8_t  stack_active_slot  = active_script_slot;
#ifdef DEBUG_SCRIPTS
  uint16_t stack_active_script_id = active_script_id;
#endif

  active_script_slot = slot;
  uint8_t state = run_active_slot();

  opcode = stack_opcode;
  param_mask = stack_param_mask;
  pc = stack_pc;
  break_script = stack_break_script;
  active_script_slot = stack_active_slot;
#ifdef DEBUG_SCRIPTS
  active_script_id = stack_active_script_id;
#endif

  return state;
}

static void run_script_first_time(uint8_t slot)
{
  script_execute_slot(slot);
}

/**
  * @brief Finds a free script slot
  *
  * Finds a free script slot by iterating over all script slots and returning the first free slot
  * found. If no free slot is found, the function will trigger a fatal error.
  *
  * @return The index of the first free script slot
  *
  * Code section: code_script
  */
static uint8_t find_free_script_slot(void)
{
  uint8_t slot;
  for (slot = 0; slot < NUM_SCRIPT_SLOTS; ++slot)
  {
    if ((vm_state.proc_state[slot] & 7) == PROC_STATE_FREE)
    {
      return slot;
    }
  }

  fatal_error(ERR_OUT_OF_SCRIPT_SLOTS);
}

static void reset_script_slot(uint8_t slot, uint8_t type, uint16_t script_or_object_id, uint8_t res_slot, uint16_t offset)
{
  invalidate_script_frames(slot);
  vm_state.proc_script_or_object_id[slot] = LSB(script_or_object_id);
  vm_state.proc_object_id_msb[slot]       = MSB(script_or_object_id);
  vm_state.proc_state[slot]               = PROC_STATE_RUNNING;

  vm_state.proc_type[slot]                = type;
  proc_res_slot[slot]                     = res_slot;
  vm_state.proc_pc[slot]                  = offset;
#ifdef SCUMM_V3
  v3_take_args(slot);
#endif
}



static uint8_t find_matching_running_script(uint8_t type_mask, uint8_t type_match, uint16_t script_or_object_id)
{
  for (uint8_t s = 0; s < NUM_SCRIPT_SLOTS; ++s) {
    if ((vm_state.proc_state[s] & 7) == PROC_STATE_FREE) {
      continue;
    }
    if (((uint8_t)(vm_state.proc_type[s] & type_mask)) != type_match) {
      continue;
    }
    if (vm_state.proc_script_or_object_id[s] == LSB(script_or_object_id) &&
        vm_state.proc_object_id_msb[s] == MSB(script_or_object_id)) {
      return s;
    }
  }
  return 0xff;
}

/**
  * @brief Reads a byte from the script.
  *
  * Reads the byte at pc and increments pc by 1.
  * 
  * @return The byte.
  *
  * Code section: code_script
  */

/**
  * @brief Reads a 16-bit word from the script.
  *
  * Reads the 16 bit word at pc and increments pc by 2.
  * 
  * @return The 16-bit word.
  *
  * Code section: code_script
  */

/** Read V2's complemented 24-bit delay into the port's increasing counter.
 * The encoded value E means delay D = 0xFFFFFF - E. Our timer stores
 * N = -D - 1 = E - 0x1000000, always negative (not a signed-24 value).
 */
static int32_t read_v2_delay_counter(void)
{
  uint32_t encoded = (uint32_t)pc[0] | ((uint32_t)pc[1] << 8) |
                     ((uint32_t)pc[2] << 16);
  pc += 3;
  return (int32_t)(encoded | 0xFF000000UL);
}

/**
  * @brief Resolves the next parameter as an 8-bit value.
  *
  * The parameter can be either a variable index or an 8-bit value.
  * If the parameter is a variable index, the value of the variable is
  * truncated to the lower 8 bits.
  * 
  * @return The resolved parameter.
  *
  * Code section: code_script
  */
/* The variable forms of resolve_next_param8/16 (script_asm.asm). */
uint8_t param_var8(void)
{
  return READ_VAR8(read_varref());
}

/**
  * @brief Resolves the next parameter as a 16-bit value.
  *
  * The parameter can be either a variable index or a 16-bit value.
  * 
  * @return The resolved parameter.
  *
  * Code section: code_script
  */
uint16_t param_var16(void)
{
  return READ_VAR(read_varref());
}

/**
  * @brief Reads a null-terminated string from the script.
  *
  * Reads the string at pc and increments pc until a null byte is found.
  * 
  * @param dest The destination buffer where the string will be stored.
  *
  * Code section: code_script
  */
#ifdef SCUMM_V3
#include "objects_v3.h"
#include "script_v3.inc"
#endif

static void read_null_terminated_string(char *dest)
{
  char c;
  while ((c = read_byte()) != 0) {
    *dest++ = c;
  }
  *dest = 0;
}

/**
  * @brief Reads a string from the script and decodes it.
  * 
  * In this case, the string is encoding space characters as
  * MSB of the character byte directly before the space.
  *
  * The resulting string in dest is null-terminated.
  *
  * @param dest The destination buffer where the decoded string will be stored.
  *
  * Code section: code_script
  */
static char read_encoded_string_null_terminated(char *dest)
{
  char c;
  char last_char = '\0';
  while ((c = read_byte()) != 0) {
    if (c & 0x80) {
      *dest = c & 0x7f;
      ++dest;
      *dest = ' ';
      ++dest;
    }
    else {
      switch (c) {
        case 0x04: {
          // special case char for printing integer variable
          int16_t value = vm_read_var(read_byte());
          dest += sprintf(dest, "%d", value);
          break;
        }
        case 0x06: {
          // insert name of object, identified by variable (id)
          uint8_t obj_id = vm_read_var8(read_byte());
          dest = vm_append_object_name(obj_id, dest);
          break;
        }
        case 0x05:
          read_byte();      /* a verb's name (one odd line in Zak) */
          break;
        case 0x07:
          // special case char for printing ASCII character from variable
          c = vm_read_var8(read_byte());
        default:
          *dest++ = c;
      }
    }
    last_char = c;
  }
  *dest = 0;
  return last_char;
}

static void jump_if_or_if_not_class_set(uint8_t class)
{
  uint16_t obj_id = resolve_next_param16();
  int16_t  offset = read_word();
  uint8_t  class_is_set = vm_state.global_game_objects[obj_id] & (class & 0xf0);

  // bit 0 is unused in the classes bitfield, we use it to indicate inverted jump logic (for untouchable)
  if (class & 1) {
    class_is_set = !class_is_set ? class : 0;
  }

  if (opcode & 0x40) {
    if (!class_is_set) {
      pc += offset;
    }
  }
  else {
    if (class_is_set) {
      pc += offset;
    }
  }
}

/* Where the next message's text goes: after an unfinished one (it ended in
 * 0x02, "keep text") or at the start of the buffer. */
static char *message_dest(void)
{
  uint8_t len = U8(strlen(message_buffer));
  if (len > 0 && message_buffer[len - 1] == 0x02) {
    return message_buffer + len - 1;
  }
  return message_buffer;
}

/* The message is in the buffer: say it, if its actor is here. */
static void say_line_finish(uint8_t actor_id, char last_char)
{
  if (actor_id == 0xff || actors.room[actor_id] == VAR_DIRECT8(VAR_SELECTED_ROOM)) {
    vm_say_line(actor_id);
    /* print(255, " ") only shuts everybody up (vm_say_line queues nothing):
     * a message marked as going would never end, and Indy's demo waits for
     * it, as do Maniac Mansion's scripts after some of its scenes */
    if (actor_id == 0xff && message_buffer[0] == ' ' && !message_buffer[1]) {
      return;
    }
    vm_write_var(VAR_MESSAGE_GOING, last_char != 0x02);
  }
}

static void say_line_with_actor(uint8_t actor_id)
{
  say_line_finish(actor_id, read_encoded_string_null_terminated(message_dest()));
}

/**
  * @brief Opcode 0x00: stop-script (current one) or break-here
  *
  * Opcodes 0x00 or 0xa0 (doesn't seem to be different) are used to stop 
  * the currently running script (as if using stop-script without parameter
  * in SCUMM).
  *
  * Opcode 0x80 is used to break the script and return to the main loop
  * for one cycle (break-here command in SCUMM). This usually is used to execute a redraw of the screen
  * before continuing the script.
  *
  * Opcode 0x20 is used to stop the music playback.
  *
  * Variant opcodes: 0x20, 0x80, 0xa0
  * 
  * Code section: code_script
  */
HSTATIC void stop_or_break(void)
{
  if (opcode == 0x80) {
    //debug_scr("break-here");
    break_script = 1;
  }
  else if (opcode == 0x20){
    //debug_scr("stop-music");
    
    if (use_sid_sounds) {
      c64_stop_music();
    }
    else {
      sound_stop_music();
    }  

  }
  else {
    //debug_scr("stop-script");
    script_stop_slot(active_script_slot);
  }
}

/**
  * @brief Opcode 0x01: put-actor
  *
  * Reads an actor id and two 8-bit values for x and y position. The actor
  * is then positioned at the given position.
  *
  * Variant opcodes: 0x21, 0x61, 0xA1, 0xE1
  *
  * Code section: code_script
  */
#ifndef SCUMM_V3
static void put_actor(void)
{
  uint8_t actor_id = resolve_next_param8();
  uint8_t x = resolve_next_param8();
  uint8_t y = resolve_next_param8();
  //debug_scr("put-actor at %d, %d", x, y);
  actor_place_at(actor_id, x, y);
}
#endif

HSTATIC void start_music(void)
{
  //debug_msg("Start music");
  uint8_t music_id = resolve_next_param8();
  if (use_sid_sounds) {
    c64_start_sound(music_id, C64SOUND_FLAG_SCRIPT);
  }
  else {
    sound_play(music_id);
  }
}

HSTATIC void actor_room(void)
{
  varref_t var_idx = read_varref();
  uint8_t actor_id = resolve_next_param8();
  //debug_scr("actor-room %d", actor_id);
  WRITE_VAR(var_idx, actor_id < NUM_ACTORS ? actors.room[actor_id] : 0);
}

/**
  * @brief Opcode 0x04: Jump if greater
  *
  * Reads a variable index and a 16-bit value. If the value of the variable is
  * greater than the value, the script will jump to the new pc. The offset is
  * signed two-complement and is a byte position relative to the opcode of the
  * script command following. An offset of 0 would therefore disable the condition
  * completely, as practically no jump will occur.
  * The value to compare with can either be a 16-bit constant value (if opcode
  * is 0x04) or a variable index (if opcode is 0x84).
  *
  * Variant opcodes: 0x84
  *
  * Code section: code_script
  */
#ifndef SCUMM_V3
static void jump_if_greater(void)
{
  varref_t var_idx = read_varref();
  uint16_t value = resolve_next_param16();
  int16_t offset = read_word();
  //debug_scr("if (VAR[%d]=%d <= %d(ind))", var_idx, READ_VAR(var_idx), value);
  if (READ_VAR(var_idx) > value) {
    pc += offset;
  }
}
#endif

/* The formats use different coordinate widths but share lookup and draw. */
HSTATIC void draw_object(void)
{
  uint16_t obj = resolve_next_param16();
#ifdef SCUMM_V3
  uint16_t x = resolve_next_param16();
  uint16_t y = resolve_next_param16();
#else
  uint8_t x = resolve_next_param8();
  uint8_t y = resolve_next_param8();
#endif
  uint8_t local_id;
#ifdef SCUMM_V3
#ifdef GAME_LOOM
  /* ScummVM: in the early EGA releases the staircase at the right of
   * room 32 glitches when Bobbin leaves by it, having come in by the other
   * stairs: drawing 540 (position kept) with 541 set is 541 at state 0 */
  if (obj == 540 && x == 0xFF && y == 0xFF && VAR_DIRECT8(VAR_SELECTED_ROOM) == 32 &&
      script_is_room_object_script(active_script_slot) &&
      (v3_obj_byte(541, V3_OBJ_OWNER_STATE) >> 4) == 1) {
    obj = 541;
  }
#endif
#ifdef GAME_INDY3
  /* ScummVM: the first close-up frame of Indy's reaction to the Grail
   * (room 87, script 200, object 899) is lost behind the second: reset the
   * frames drawn before it starts */
  if (obj == 899 && VAR_DIRECT8(VAR_SELECTED_ROOM) == 87 && current_script_is(200) &&
      v3_read_var(VAR_TIMER_NEXT) != 12) {
    uint8_t i;
    for (i = 0; i < num_objects; ++i) {
      uint16_t o = obj_id[i];
      if (o) {
        v3_obj_set_byte(o, V3_OBJ_OWNER_STATE,
                        (uint8_t)(v3_obj_byte(o, V3_OBJ_OWNER_STATE) & 0x0F));
      }
    }
  }
#endif
#endif
  local_id = vm_get_local_object_id(obj);
  if (local_id != 0xff) {
    vm_draw_object(local_id, (uint8_t)x, (uint8_t)y);
  }
}

HSTATIC void assign_array(void)
{
  varref_t var_idx = read_varref();
  uint8_t array_size = read_byte();
  //debug_scr("assign array at VAR[%d] (size=%d)", var_idx, array_size);
  do {
    /* setVarRange byte operands are unsigned in both V2 and V3. */
    uint16_t value = (opcode & 0x80) ? read_word() : U16(read_byte());
    WRITE_VAR(var_idx, value);
    ++var_idx;
  } 
  while (--array_size);
}

/**
  * @brief Opcode 0x08: Jump if equal
  *
  * Reads a variable index and a 16-bit value. If the value of the variable is
  * equal to the value, the script will jump to the new pc. The offset is
  * signed two-complement and is a byte position relative to the opcode of the
  * script command following. An offset of 0 would therefore disable the
  * condition completely, as practically no jump will occur.
  * The value to compare with can either be a 16-bit constant value (if opcode
  * is 0x08) or a variable index (if opcode is 0x88).
  *
  * Code section: code_script
  */
HSTATIC void jump_if_equal(void)
{
  varref_t var_idx = read_varref();
  uint16_t value = resolve_next_param16();
  int16_t offset = read_word();
  //debug_scr("if (VAR[%d]=%d != %d(ind))", var_idx, READ_VAR(var_idx), value);
  if (READ_VAR(var_idx) == value) {
    pc += offset;
  }
}

HSTATIC void face_towards(void)
{
  uint8_t actor_id = resolve_next_param8();
  uint16_t object_or_actor_id = resolve_next_param16();

  uint8_t local_id = actors.local_id[actor_id];
  if (local_id == 0xff) {
    return;
  }

  uint8_t x1 = actors.x[actor_id];
  uint8_t x2, y2;
#ifdef SCUMM_V3
  uint8_t y1 = actors.y[actor_id] - actors.elevation[actor_id];
  if (vm_get_object_position(object_or_actor_id, &x2, &y2)) {
#ifndef GAME_MM
    walkbox_correct_position_to_closest_box(actor_id, &x2, &y2);
#endif
    uint8_t diff_x = abs8((int8_t)x2 - (int8_t)x1);
    uint8_t diff_y = abs8((int8_t)y2 - (int8_t)y1);
    uint8_t new_dir;
    if (diff_x > diff_y) {
      new_dir = x2 > x1 ? FACING_RIGHT : FACING_LEFT;
    }
    else {
      new_dir = y2 > y1 ? FACING_FRONT : FACING_BACK;
    }
    actor_stop_and_turn(actor_id, new_dir);
  }
#else
  uint8_t target_kind;
  /* An inventory object's position is its owner's, even if its original
   * room object is still present in the room resource. */
  if (object_or_actor_id >= NUM_ACTORS &&
      object_or_actor_id < sizeof(vm_state.global_game_objects) &&
      inv_object_available(object_or_actor_id)) {
    uint8_t owner = vm_state.global_game_objects[object_or_actor_id] & 0x0f;
    if (owner != 0 && owner < NUM_ACTORS && actors.local_id[owner] != 0xff) {
      x2 = actors.x[owner];
      y2 = actors.y[owner];
      target_kind = 2;
    }
    else {
      target_kind = 0;
    }
  }
  else {
    target_kind = vm_get_object_position(object_or_actor_id, &x2, &y2);
  }
  if (target_kind) {
    uint8_t y1 = actors.y[actor_id];
    uint8_t distance_x = x2 > x1 ? x2 - x1 : x1 - x2;
    uint8_t new_dir;
    /* Actor::faceToObject uses logical positions and a two-column threshold. */
    if (target_kind == 1) {
      y2 = actors.y[object_or_actor_id];
    }
    if (distance_x < 2) {
      new_dir = y1 > y2 ? FACING_BACK : FACING_FRONT;
    }
    else {
      new_dir = x1 < x2 ? FACING_RIGHT : FACING_LEFT;
    }
    actor_turn_v2(actor_id, new_dir);
  }
#endif
}

#ifndef SCUMM_V3
static void assign_variable_indirect(void)
{
  varref_t var_idx = read_varref();
  var_idx = vm_state.variables_lo[var_idx]; // direct read, avoid any automatic indirection that might happen with vm_read_var8
  uint16_t value = resolve_next_param16();
  WRITE_VAR(var_idx, value);
}
#endif

#ifdef SCUMM_V3
/* v3 overrides these opcodes (its object header has no preposition) */
static void set_preposition(void)
{
}
#else
static void set_preposition(void)
{
  SAVE_DS_AUTO_RESTORE

  uint16_t obj_id = resolve_next_param16();
  uint8_t preposition = read_byte();

  struct object_code *obj_hdr = vm_get_object_hdr(obj_id);
  if (obj_hdr) {
    obj_hdr->walk_to_y_and_preposition = (obj_hdr->walk_to_y_and_preposition & 0x1f) | (preposition << 5);
  }
}
#endif

/**
  * @brief Opcode 0x07: state-of
  * 
  * If the opcode bit 6 is set, the object state is cleared, otherwise it is set.
  * As an object active state is relevant for screen rendering (used for showing/
  * hiding an object), a screen update is requested after the state change.
  *
  * Variant opcodes: 0x47, 0x87, 0xC7
  *
  * Code section: code_script
  */
#ifndef SCUMM_V3
static void state_of(void)
{
  uint16_t obj_id = resolve_next_param16();
  if (opcode & 0x40) {
    //debug_scr("state-of %d is OFF", obj_id);
    vm_state.global_game_objects[obj_id] &= U8(~OBJ_STATE);
  }
  else {
    //debug_scr("state-of %d is ON", obj_id);
    vm_state.global_game_objects[obj_id] |= OBJ_STATE;
  }
  if (vm_get_local_object_id(obj_id) != 0xff) {
    vm_update_bg();
    vm_update_actors();
  }
}
#endif

/**
  * @brief Opcode 0x0c: Resource cmd
  *
  * A subcode is read and the resource id is resolved. Depending on the subcode,
  * the resource type is determined and the resource is either provided or locked.
  *
  * Providing a resource make sure it is available in memory. If the resource is
  * still available, an unnecessary reload is avoided. Locking a resource makes
  * sure that it is not unloaded from memory as long as it stays locked. 
  *
  * Note that there is an exception for room resources which will only get pre-cached
  * in disk cache (attic ram). They won't actually land in the heap, yet.
  *
  * Variant opcodes: 0x8c
  *
  * Code section: code_script
  */
static void resource_cmd(void)
{
  uint8_t resource_id = resolve_next_param8();
  uint8_t sub_opcode = read_byte();

#ifdef SCUMM_V3
  /* a local script (load, unlock, lock) is part of its room */
  if ((sub_opcode & 0xF0) == 0x50 && resource_id >= V3_FIRST_LOCAL_SCRIPT) return;
#endif

  switch (sub_opcode) {
    case 0x21: {
      //debug_scr("load-costume %d", resource_id);
      res_provide(RES_TYPE_COSTUME, resource_id, 0);
      break;
    }
    case 0x22:
      //debug_scr("unlock-costume %d", resource_id);
      res_unlock(RES_TYPE_COSTUME, resource_id, 0);
      break;
    case 0x23:
      //debug_scr("lock-costume %d", resource_id);
      res_lock(RES_TYPE_COSTUME, resource_id, 0);
      break;
    case 0x31:
      //debug_scr("load-room %d", resource_id);
#ifdef GAME_MM
      res_provide(RES_TYPE_ROOM, resource_id, 0);
#else
      // rooms we will not really load into heap (just one room shall be present there, as our heap is very limited)
      // we will just do a pre-cache operation which will make sure it is in attic ram disk cache in case we are
      // running from real physical floppy disks.
      res_precache(RES_TYPE_ROOM, resource_id);
#endif
      break;
    case 0x32:
      //debug_scr("unlock-room %d", resource_id);
      res_unlock(RES_TYPE_ROOM, resource_id, 0);
      break;
    case 0x33:
      //debug_scr("lock-room %d", resource_id);
      res_lock(RES_TYPE_ROOM, resource_id, 0);
      break;
    case 0x51:
      //debug_scr("load-script %d", resource_id);
      res_provide(RES_TYPE_SCRIPT, resource_id, 0);
      break;
    case 0x52:
      //debug_scr("unlock-script %d", resource_id);
      res_unlock(RES_TYPE_SCRIPT, resource_id, 0);
      break;
    case 0x53:
      //debug_scr("lock-script %d", resource_id);
      res_lock(RES_TYPE_SCRIPT, resource_id, 0);
      break;
    case 0x61:
      //debug_scr("load-sound %d", resource_id);
      res_provide(RES_TYPE_SOUND, resource_id, 0);
      break;
    case 0x62:
      //debug_scr("unlock-sound %d", resource_id);
      res_unlock(RES_TYPE_SOUND, resource_id, 0);
      break;
    case 0x63:
      //debug_scr("lock-sound %d", resource_id);
      res_lock(RES_TYPE_SOUND, resource_id, 0);
      break;
    default:
#ifdef GAME_MM
      //debug_out("unknown sub-opcode %x", sub_opcode);
      fatal_error(ERR_UNKNOWN_RESOURCE_OPERATION);
#else
      debug_out("unknown sub-opcode %x", sub_opcode);
      //fatal_error(ERR_UNKNOWN_RESOURCE_OPERATION);
#endif
  }
}

HSTATIC void walk_to_actor(void)
{
  uint8_t actor_id1 = resolve_next_param8();
  uint8_t actor_id2 = resolve_next_param8();
  uint8_t target_distance = read_byte();

#ifdef SCUMM_V3
  actor_v3_t *actor, *target;
  uint16_t distance;
  int16_t x, y;
  /* ScummVM's shared walkActorToActor requires both actors in the room.
   * V3 positions and distances are pixels, not the V2 display units. */
  if (actor_id1 >= NUM_ACTORS || actor_id2 >= NUM_ACTORS ||
      actor_id1 >= VM_ACTOR_COUNT ||
      actor_id2 >= VM_ACTOR_COUNT ||
      actors.room[actor_id1] != VAR_DIRECT8(VAR_SELECTED_ROOM) ||
      actors.room[actor_id2] != VAR_DIRECT8(VAR_SELECTED_ROOM)) return;
  actor = &actors.v3[actor_id1];
  target = &actors.v3[actor_id2];
  distance = target_distance;
  if (target_distance == 0xff) {
    uint16_t actor_width = actor->scale_x == 255 ? (uint16_t)actor->width :
        (uint16_t)actor->scale_x * actor->width / 255u;
    uint16_t target_width = target->scale_x == 255 ? (uint16_t)target->width :
        (uint16_t)target->scale_x * target->width / 255u;
    distance = actor_width + target_width / 2;
  }
  x = target->x;
  y = target->y;
  if (x < actor->x) x += (int16_t)distance;
  else x -= (int16_t)distance;
  actor_walk_pixels_v3(actor_id1, x, y, 0xff);
#else
  if (actor_id1 >= VM_ACTOR_COUNT || 
      actor_id2 >= VM_ACTOR_COUNT || 
      actors.room[actor_id1] != actors.room[actor_id2]) {
    return;
  }

  uint8_t x  = actors.x[actor_id2];
  uint8_t y  = actors.y[actor_id2];
  uint8_t cx = actors.x[actor_id1];
  uint8_t cy = actors.y[actor_id1];

  if (cx < x) {
    x -= target_distance;
  }
  else {
    x += target_distance;
  }

  if (actors.room[actor_id1] != VAR_DIRECT8(VAR_SELECTED_ROOM)) {
    actors.x[actor_id1] = x;
    actors.y[actor_id1] = y;
    return;    
  }

  actor_walk_to(actor_id1, x, y, 0xff);
#endif
}

HSTATIC void put_actor_at_object(void)
{
  uint8_t actor_id = resolve_next_param8();
  uint16_t object_id = resolve_next_param16();
#ifdef SCUMM_V3
  int16_t x, y;
  uint8_t dir;
  if (!vm_get_object_walk_v3(object_id, &x, &y, &dir)) {
    x = 240;
    y = 120;
  }
  if (actor_id == VAR_DIRECT8(VAR_SELECTED_ACTOR)) v3_ego_placed = 1;
  actor_place_pixels_v3(actor_id, x, y);
#else
  uint8_t x, y;
  if (vm_get_object_position(object_id, &x, &y) == 0) {
    x = 30;
    y = 60;
  }
  else {
    walkbox_correct_position_to_closest_box(actor_id, &x, &y);
  }
  actor_place_at(actor_id, x, y);
#endif
}

HSTATIC void owner_of(void)
{
  varref_t var_idx = read_varref();
  uint16_t obj_id = resolve_next_param16();
  //debug_scr("owner-of %d is %d", obj_id, vm_state.global_game_objects[obj_id] & 0x0f);
  WRITE_VAR(var_idx, vm_state.global_game_objects[obj_id] & 0x0f);
}

#ifndef SCUMM_V3
static void do_animation(void)
{
  uint8_t actor_id = resolve_next_param8();
  uint8_t animation_id = resolve_next_param8();
#ifndef GAME_MM
  // ScummVM bug #1339: on Mars (pseudo-room 182) script 82's "I can't
  // breathe" turns the kid as well, which makes it very hard to walk back.
  if (animation_id == 246 && VAR_DIRECT8(VAR_SELECTED_ROOM) == 182 &&
      current_script_is(82)) {
    return;
  }
#endif
  // Some V2 scripts use script IDs as actor IDs; ScummVM ignores them.
  if (actor_id >= NUM_ACTORS) {
    return;
  }
  uint8_t local_id = actors.local_id[actor_id];
  if (local_id != 0xff) {
    if (animation_id < 0xf4) {
      animation_id &= ~0x03;
      animation_id |= actors.dir[actor_id];
    }
    actor_start_animation(local_id, animation_id);
  }
  else {
    if ((animation_id & 0xfc) == 0xf8) {
      actors.dir[actor_id] = animation_id & 0x03;
    }
  }
}
#endif

#ifndef SCUMM_V3
static void camera_pan_to(void)
{
  uint8_t x = resolve_next_param8();
  //debug_scr("camera-pan-to %d", x);
  vm_camera_pan_to(x);
}
#endif

/**
  * @brief Opcode 0x13: Actor ops
  * 
  * Used to configure actors. The subcode is read and the actor id is resolved.
  * Depending on the subcode, different actor properties are set.
  *
  * Variant opcodes: 0x53, 0x93, 0xD3
  *
  * Code section: code_script
  */
#ifndef SCUMM_V3
static void actor_ops(void)
{
  //debug_msg("Actor ops");
  uint8_t actor_id   = resolve_next_param8();
  uint8_t param      = resolve_next_param8();
  uint8_t sub_opcode = read_byte();

  switch (sub_opcode) {
    case 0x01:
      //debug_scr("actor %d sound %d", actor_id, param);
      actors.sound[actor_id] = param;
      break;
    case 0x02:
      actor_map_palette(actor_id, read_byte(), param);
      break;
    case 0x03:
      read_null_terminated_string(actors.name[actor_id]);
      //debug_scr("actor %d name \"%s\"", actor_id, actors.name[actor_id]);
      break;
    case 0x04:
      //debug_scr("actor %d costume %d", actor_id, param);
      actor_change_costume(actor_id, param);
      break;
    case 0x05:
      //debug_scr("actor %d talk-color %d", actor_id, param);
      actors.talk_color[actor_id] = param;
      break;
  }
}
#endif

/**
  * @brief Opcode 0x14: say-line (or print-line)
  *
  * Outputs a text message to the screen. The actor id is resolved and the
  * dialog string is read/decoded from the script.
  *
  * If the actor id is 0xff, the text is printed as a message from the game
  * with a default color. No actor talking animation will be triggered
  * in that case.
  *
  * The text is displayed on screen immediately. No update screen request is
  * necessary.
  * 
  * Code section: code_script
  */
static void say_line(void)
{
  uint8_t actor_id = resolve_next_param8();
  say_line_with_actor(actor_id);
}

static void find_actor(void)
{
  varref_t var_idx = read_varref();
  uint8_t x = resolve_next_param8();
  uint8_t y = resolve_next_param8();
  //debug_scr("find-actor %d at %d, %d", actor_id, x, y);
  WRITE_VAR(var_idx, actor_find(x, y));
}

/**
  * @brief Opcode 0x16: random_number
  * 
  * Creates a random number in the range [0..upper_bound] (including the upper_bound).
  * The random number is stored in the variable that is specified by the first parameter.
  *
  * Variant opcodes: 0x96
  *
  * Code section: code_script
  */
HSTATIC void random_number(void)
{
  varref_t var_idx = read_varref();
  uint8_t upper_bound = resolve_next_param8();
  //debug_scr("VAR[%d] = random %d", var_idx, upper_bound);
  uint8_t rnd_number = (uint8_t)(((uint16_t)util_random() * (uint16_t)(upper_bound + 1)) >> 8);
  WRITE_VAR(var_idx, rnd_number);
}

static void set_or_clear_untouchable(void)
{
  uint16_t obj_id = resolve_next_param16();
  if (opcode & 0x40) {
    //debug_scr("class-of %d is UNTOUCHABLE", obj_id);
    vm_state.global_game_objects[obj_id] |= OBJ_CLASS_UNTOUCHABLE;
  }
  else {
    //debug_scr("class-of %d is TOUCHABLE", obj_id);
    vm_state.global_game_objects[obj_id] &= ~OBJ_CLASS_UNTOUCHABLE;
  }
}

/**
  * @brief Opcode 0x18: Jump or restart
  * 
  * Opcode 0x18:
  * Reads a 16 bit offset value and jumps to the new pc. An offset of 0 means
  * that the script will continue with the next opcode. The offset is signed
  * two-complement.
  *
  * Opcide 0x98:
  * Will restart the game from the beginning.
  *
  * Code section: code_script
  */
static void jump_or_restart(void)
{
  if (!(opcode & 0x80)) {
    int16_t offset = (int16_t)read_word();
    pc += offset;
    //debug_scr("jump %x", (uint16_t)(pc - NEAR_U8_PTR(RES_MAPPED) - 4));
  }
  else {
    //debug_scr("restart");
    vm_flags |= VM_FLAGS_RESET_RESTART;
  }
}

#if defined(SCUMM_V4) || defined(GAME_INDY3)
#define INV_SCRIPT
#endif
#ifdef INV_SCRIPT
/* ScummVM runInventoryScript: the game draws its inventory (as verbs) with
 * the script variable 34 names. (Indy 3 too; Loom has none.) */
static void inventory_script_v4(uint16_t arg)
{
  script_start_args_v3((uint8_t)VAR_DIRECT8(34), arg, 0, 0);
}
#endif

/**
  * @brief Opcode 0x1A: Assign variable
  *
  * Assigns a value to a variable. The variable index is read from the script as
  * the first parameter, and the value is read as the next 16-bit value. The value
  * can either be a 16-bit constant value or a variable index (if opcode is 0x9A).
  *
  * Variant opcodes: 0x9A
  *
  * Code section: code_script
  */
HSTATIC void assign_variable(void)
{
  //debug_scr("assign-variable");
  varref_t var_idx = read_varref();
  uint16_t value = resolve_next_param16();
#if defined(GAME_MM) && !defined(SCUMM_V3)
  // As the manual says (ScummVM restores it): a click on the sentence line
  // does the sentence. The input script (4) clears variable 34 for it, where
  // Zak's sets it.
  if (var_idx == 34 && value == 0 && current_script_is(SCRIPT_ID_INPUT_EVENT) &&
      VAR_DIRECT8(VAR_INPUT_EVENT) == INPUT_EVENT_SENTENCE_CLICK) {
    value = 1;
  }
#endif
  WRITE_VAR(var_idx, value);
}

static void jump_if_or_if_not_untouchable(void)
{
  // Set bit 0 to indicate this jump uses inverted logic compared to the other 
  // class-related jump opcodes
  jump_if_or_if_not_class_set(OBJ_CLASS_UNTOUCHABLE | 1);
}

static void assign_bit_variable(void)
{
  //debug_scr("assign-bit-variable");
  uint16_t bit_var_hi = read_word();   // (two statements: the order of the reads
  bit_var_hi += resolve_next_param8(); //  matters, and C leaves it to the compiler)
  uint8_t bit_var_lo = U8(bit_var_hi & 0x0f);
  bit_var_hi >>= 4;
  if (resolve_next_param8()) {
    //debug_scr("set bit variable %x.%x", bit_var_hi, bit_var_lo);
    vm_write_var(U8(bit_var_hi), vm_read_var(U8(bit_var_hi)) | (1 << bit_var_lo));
  }
  else {
    //debug_scr("clear bit variable %x.%x", bit_var_hi, bit_var_lo);
    vm_write_var(U8(bit_var_hi), vm_read_var(U8(bit_var_hi)) & ~(1 << bit_var_lo));
  }
}

HSTATIC void start_sound(void)
{
  //debug_scr("start-sound");
  uint8_t sound_id = resolve_next_param8();
#if !defined(GAME_MM) || defined(SCUMM_V3)
  vm_write_var(VAR_LAST_SOUND, sound_id);
#endif
#ifdef SCUMM_V3
  vm_write_var(VAR_MUSIC_TIMER, 0);       /* (ScummVM's o5_startSound) */
#endif

  if (use_sid_sounds) {
    c64_start_sound(sound_id, C64SOUND_FLAG_SCRIPT);
  }
  else {
    sound_play(sound_id);
  }
}

#ifndef SCUMM_V3
static void jump_if_not_class_of(void)
{
  uint16_t obj_id = resolve_next_param16();
  uint8_t class = resolve_next_param8();
  int16_t offset = read_word();

  SAVE_DS_AUTO_RESTORE
  struct object_code *obj_hdr = vm_get_object_hdr(obj_id);
  if (!obj_hdr || (obj_hdr->classes & class) != class) {
    pc += offset;
  }
}
#endif

#ifndef SCUMM_V3
static void walk_to(void)
{
  uint8_t actor_id = resolve_next_param8();
  uint8_t x = resolve_next_param8();
  uint8_t y = resolve_next_param8();
  actor_walk_to(actor_id, x, y, 0xff);
}
#endif

HSTATIC void savegame_operation(void)
{
  char savegame_filename[10];

  varref_t var_idx       = read_varref();
  uint8_t sub_opcode     = resolve_next_param8();
  uint8_t savegame_slot  = sub_opcode & 0x1f;
  
  sub_opcode &= 0xe0;

  uint8_t result = 0;

  switch (sub_opcode) {

    case 0x00:
      result = 32;
      break;

    case 0x20:
      // print message on screen:
      //  1 = put save disk in drive A
      //  2 = put save disk in drive B
      // >2 = not asking for a disk
      result = 1;
      break;

    case 0x40:
      if (vm_load_game(savegame_slot)) {
        result = 5; // load error
      }
      else {
        result = 3; // load ok
      }
      break;

    case 0x80:
      // save
      if (vm_save_game(savegame_slot)) {
        result = 2; // save error
      }
      // result = 0 -> save ok
      break;
    
    case 0xc0:
#ifndef GAME_MM
      vm_insert_savegames_image();
#endif
      if (vm_savegame_exists(savegame_slot)) {
        result = 6;
      }
      else {
        result = 7;
      }
      break;
    
  }

  WRITE_VAR(var_idx, result);
}

/* V2 keeps actor positions in display units; V3 stores logical pixels. */
#ifdef SCUMM_V3
/* ScummVM o5_getActorX / Y: an actor's or an object's position. DOS Indy 3
 * gives the number as a byte, Loom and Monkey Island as a word. */
static uint16_t actor_or_object_pos(uint8_t want_y)
{
  uint16_t id;
#ifdef GAME_INDY3
  id = resolve_next_param8();
#else
  id = resolve_next_param16();
#endif
  return vm_position_v3(id, want_y);
}
#endif

HSTATIC void actor_y(void)
{
  varref_t var_idx = read_varref();
#ifdef SCUMM_V3
  uint16_t value = actor_or_object_pos(1);
  WRITE_VAR(var_idx, value);
#else
  uint8_t actor_id = resolve_next_param8();
  WRITE_VAR(var_idx, actors.y[actor_id]);
#endif
}

#ifdef SCUMM_V3
static void come_out_door(void)
{
}
#else
static void come_out_door(void)
{
  SAVE_DS_AUTO_RESTORE

  uint16_t arrive_at_object_id = resolve_next_param16();
  uint8_t  new_room_id         = resolve_next_param8();

  uint8_t walk_to_x = read_byte();
  uint8_t walk_to_y = read_byte();

  uint8_t actor_id = VAR_DIRECT8(VAR_SELECTED_ACTOR);
  
  actor_put_in_room(actor_id, new_room_id);

  // Changing room will break the current script (and terminate it if we are a room script).
  // The current opcode will continue to be executed (this function), but the script
  // will not continue its execution cycle afterwards. Also, the resource of this 
  // script might be deleted from memory already if it was a room script. Therefore,
  // we must not access any further script bytes anymore past this point.
  room_reload = 1;
  vm_set_current_room(new_room_id);

  struct object_code *obj_hdr = vm_get_room_object_hdr(arrive_at_object_id);
  uint8_t x = obj_hdr->walk_to_x;
  uint8_t y = (obj_hdr->walk_to_y_and_preposition & 0x1f) << 2;
  uint8_t dir = actor_invert_direction(obj_hdr->height_and_actor_dir & 0x03);
  actor_place_at(actor_id, x, y);
  actor_change_direction(actors.local_id[actor_id], dir);
  actor_stop_and_turn(actor_id, dir);
  vm_set_camera_to(actors.x[actor_id]);
  vm_set_camera_follow_actor(actor_id);
#ifdef INV_SCRIPT
  inventory_script_v4(0);        /* (ScummVM setCameraFollows) */
#endif
  vm_revert_sentence();

  /* The two trailing V2 coordinates are signed; any negative value skips the walk. */
  if (walk_to_x < 0x80 && walk_to_y < 0x80) {
    actor_walk_to(actor_id, walk_to_x, walk_to_y, 0xff);
  }
}
#endif

/**
  * @brief Opcode 0x28: Jump if equal or not equal zero
  *
  * Reads a variable index and compares it to zero. Depending on the opcode, the
  * script will jump to the new pc if the variable is equal to zero (opcode 0x28)
  * or not equal to zero (opcode 0xA8). The offset is signed two-complement and
  * is a byte position relative to the opcode of the script command following.
  * An offset of 0 would therefore disable the condition completely, as practically
  * no jump will occur.
  *
  * Variant opcodes: 0xA8
  *
  * Code section: code_script
  */
HSTATIC void jump_if_or_if_not_equal_zero(void)
{
  varref_t var_idx = read_varref();
  int16_t offset = read_word();
  if (opcode & param_mask) {
    //debug_msg("Jump if equal zero");
    if (READ_VAR(var_idx) == 0) {
      pc += offset;
    }
  }
  else {
    //debug_msg("Jump if not equal zero");
    if (READ_VAR(var_idx) != 0) {
      pc += offset;
    }
  }
}

HSTATIC void set_owner_of(void)
{
  uint16_t obj_id   = resolve_next_param16();
  uint8_t  owner_id = resolve_next_param8();

  //debug_scr("owner-of %d is %d", obj_id, owner_id);
  
  if (owner_id == 0) {
    SAVE_DS_AUTO_RESTORE
    uint8_t inv_pos = inv_get_position_by_id(obj_id);
    if (inv_pos != 0xff) {
      inv_remove_object(inv_pos);
      for (uint8_t i = 0; i < NUM_SCRIPT_SLOTS; ++i) {
        if (vm_state.proc_state[i] != PROC_STATE_FREE && 
            vm_state.proc_type[i] & PROC_TYPE_INVENTORY && 
            make16(vm_state.proc_script_or_object_id[i], vm_state.proc_object_id_msb[i]) == obj_id) {
          script_stop_slot(i);
        }
      }
    }
  }
  vm_state.global_game_objects[obj_id] = (vm_state.global_game_objects[obj_id] & 0xf0) | owner_id;
  vm_update_inventory();
#ifdef SCUMM_V3
  /* V3 keeps a separate owner/state table alongside the VM's mirror. */
  if (obj_id && obj_id < V3_NUM_OBJECTS) {
    v3_obj_set_byte(obj_id, V3_OBJ_OWNER_STATE,
        (uint8_t)((v3_obj_byte(obj_id, V3_OBJ_OWNER_STATE) & 0xf0) | (owner_id & 0x0f)));
  }
#endif
#ifdef INV_SCRIPT
  inventory_script_v4(0);
#endif
}

#ifndef SCUMM_V3
static void add_or_sub_var_indirect(void)
{
  uint8_t var_idx = read_byte();
  var_idx = VAR_DIRECT8(var_idx);
  uint16_t value = VAR_DIRECT(var_idx);
  uint16_t diff = resolve_next_param16();
  value = (opcode & 0x40) ? value - diff : value + diff;
  vm_write_var(var_idx, value);
}
#endif

/**
  * @brief Opcode 0x2B: sleep-for using value from a variable
  * 
  * Reads a variable index and delays the script execution by the negative value
  * of the variable. The delay is calculated as -1 - variable_value. The timer
  * will count upwards and resume execution of the script once it reaaches 0.
  *
  * Code section: code_script
  */
static void sleep_for_variable(void)
{
#ifndef SCUMM_V3
  /* 0xAB is switchCostumeSet: a no-op for the Amiga V2 games. */
  if (opcode & 0x80) {
    return;
  }
#endif
  varref_t var_idx = read_varref();
  int32_t negative_ticks = -1 - (int32_t)READ_VAR(var_idx);
  vm_set_script_wait_timer(negative_ticks);
}

static void blank_else_draw_sentence(void)
{
  if (opcode & 0x80) {
    vm_print_sentence();
  }
  else {
    varref_t var_idx = read_varref();
    uint8_t value = read_byte();
    WRITE_VAR(var_idx, value);
  }
}

/**
  * @brief Opcode 0x2D: put-actor a in-room r
  *
  * Reads the actor id and the room id from the script and places the actor in
  * the room.
  *
  * Variant opcodes: 0x6D, 0xAD, 0xED
  *
  * Code section: code_script
  */
#ifndef SCUMM_V3
static void put_actor_in_room(void)
{
  uint8_t actor_id = resolve_next_param8();
  uint8_t room_id = resolve_next_param8();
  actor_put_in_room(actor_id, room_id);
  /* V2 room zero removes the actor and resets its logical position. */
  if (room_id == 0) {
    actors.x[actor_id] = 0;
    actors.y[actor_id] = 0;
  }
#ifndef GAME_MM
  // ScummVM bug #2285: after the blue crystal's cutscene (object 344 locked)
  // the Caponian (actor 7) is put in his disguise (variable 245 = $18), but
  // not into the space ship (room 10), the phone company's back room (16),
  // or from the space ship.
  if (actor_id == 7 && (vm_state.global_game_objects[344] & OBJ_CLASS_LOCKED) &&
      room_id != 10 && room_id != 16 && VAR_DIRECT8(VAR_SELECTED_ROOM) != 10) {
    vm_write_var(245, 0x18);
  }
#endif
  //debug_scr("put-actor %d in-room %d", actor_id, room_id);
}
#endif

/**
  * @brief Opcode 0x2E/0xAE: sleep-for or wait-for-message
  * 
  * If the opcode is 0x2E, the script will pause for a certain amount of time.
  * Reads 24 bits of ticks value for the wait timer. Note that the amount
  * of ticks that the script should pause actually needs to be calculated by
  * ticks_to_wait = 0xffffff - param_value.
  *
  * If the opcode is 0xAE, the script will wait until the current message is
  * processed. If the message is still going, the script will be paused and
  * the pc will be decremented to repeat the wait-for-message command in the
  * next script cycle.
  *
  * Code section: code_script
  */
#ifndef SCUMM_V3
static void sleep_for_or_wait_for_message(void)
{
  if (!(opcode & 0x80)) {
    //debug_scr("sleep-for");
    int32_t negative_ticks = read_v2_delay_counter();
    vm_set_script_wait_timer(negative_ticks);
  }
  else {
    //debug_scr("wait-for-message");
    if (VAR_DIRECT8(VAR_MESSAGE_GOING)) {
      --pc;
      break_script = 1;
    }
  }
}
#endif

static void jump_if_or_if_not_locked(void)
{
  jump_if_or_if_not_class_set(OBJ_CLASS_LOCKED);
}

HSTATIC void set_box(void)
{
#ifdef SCUMM_V4
  /* matrixOps (ScummVM o5_matrixOps): a sub-op, then its parameters: flags,
   * a box's scale, or its scale slot; 4 (make the box matrix) has nothing to
   * do here. */
  uint8_t save_op = opcode, save_mask = param_mask;
  uint8_t sub = read_byte();
  opcode = sub;
  param_mask = 0x80;
  if ((uint8_t)((sub & 0x1F) - 1) < 3) {
    uint8_t box = resolve_next_param8();
    uint8_t value = resolve_next_param8();
    if ((sub & 0x1F) == 1) walkbox_set_classes_v3(box, value);
    else {
      uint16_t scale = value;
      if ((sub & 0x1F) == 3) scale = (uint16_t)((uint16_t)(scale - 1) | 0x8000);
      if (box < num_walk_boxes) {       /* the word in the room's box record */
        SAVE_DS_AUTO_RESTORE
        uint8_t *p;
        map_ds_resource(room_res_slot);
        p = (uint8_t *)walk_boxes + (uint16_t)box * 20 + 18;
        p[0] = LSB(scale); p[1] = MSB(scale);
      }
    }
  }
  opcode = save_op;
  param_mask = save_mask;
  return;
#else
  uint8_t box_id = resolve_next_param8();
  uint8_t class  = read_byte();
  //debug_out("set-box %d to %d", box_id, class);
#ifdef SCUMM_V3
  walkbox_set_classes_v3(box_id, class);
#else
  walk_box_classes[box_id] = class;
#endif
#endif
}

/**
  * @brief Opcode 0x31: assign from bit variable
  *
  * Reads a variable index and a 16-bit value. The value is used as a bit variable
  * and the bit is assigned to the variable index. The bit variable is read from
  * the script as the first parameter.
  *
  * Variant opcodes: 0xB1
  *
  * Code section: code_script
  */
static void assign_from_bit_variable(void)
{
  varref_t var_idx = read_varref();
  uint16_t bit_var_hi = read_word();   // (two statements: the order of the reads
  bit_var_hi += resolve_next_param8(); //  matters, and C leaves it to the compiler)
  uint8_t bit_var_lo = U8(bit_var_hi & 0x0f);
  bit_var_hi >>= 4;
  //debug_scr("VAR[%d] = bit-variable %x.%x", var_idx, bit_var_hi, bit_var_lo);
  WRITE_VAR(var_idx, (vm_read_var(U8(bit_var_hi)) >> bit_var_lo) & 1);
}

#ifndef SCUMM_V3
static void camera_at(void)
{
  uint8_t new_camera_x = resolve_next_param8();
  //debug_scr("camera-at %d", new_camera_x);
  vm_set_camera_to(new_camera_x);
}
#endif

static void update_room(void)
{
  uint8_t var1 = resolve_next_param8();
  uint8_t var2 = resolve_next_param8();

  uint8_t sub_opcode = read_byte() & 0x1f;
  switch (sub_opcode) {
    case 1: {
      uint16_t max_cam = room_width_chars - 20;
      //debug_out("room width %u var1 %u var2 %u", room_width_chars, var1, var2);
      var1 = max(var1, U8(20));
      var2 = max(var2, U8(20));
      var1 = U8(min(U16(var1), max_cam));
      var2 = U8(min(U16(var2), max_cam));
      vm_write_var(VAR_CAMERA_MIN, var1);
      vm_write_var(VAR_CAMERA_MAX, var2);
      break;
    }
    case 2:
      //debug_out("opcode: %u v1 %u v2 %u", sub_opcode, var1, var2);
      // Modify palette 14 as it is the room palette
      fwd_gfx_copy_palette(14, var1, var2);
      vm_update_bg();
      break;
  default:
    break;
  }
}

HSTATIC void proximity(void)
{
  varref_t var_idx = read_varref();
  uint16_t object1_id = resolve_next_param16();
  uint16_t object2_id = resolve_next_param16();

  WRITE_VAR(var_idx, vm_calc_proximity(object1_id, object2_id));
}

HSTATIC void do_sentence(void)
{
  //debug_scr("do-sentence");
  uint8_t sentence_verb = resolve_next_param8();

  if (sentence_verb == 0xfb) {
    // debug_scr("  sentence_verb: %d = RESET", sentence_verb);
    vm_revert_sentence();
    return;
  }
#ifdef SCUMM_V3
  else if (sentence_verb == 0xfe) {   /* v3's stop (v2's is 0xFC) */
#else
  else if (sentence_verb == 0xfc) {
#endif
    //debug_scr("  sentence_verb: %d = STOP", sentence_verb);
    sentence_stack.num_entries = 0;
#ifdef SCUMM_V3
    script_stop((uint8_t)VAR_DIRECT8(VAR_SENTENCE_SCRIPT));
#else
    script_stop(SCRIPT_ID_SENTENCE);
#endif
    return;
  }

  uint16_t sentence_noun1 = resolve_next_param16(); // will be script id in case of a "special verb"
  uint16_t sentence_noun2 = resolve_next_param16();
#ifdef GAME_LOOM
  /* ScummVM: in room 38 clicking the open cell door (623) lets Bobbin walk
   * through the shut one; its wall (609) checks the door */
  if (sentence_noun1 == 623 && VAR_DIRECT8(VAR_SELECTED_ROOM) == 38) {
    sentence_noun1 = 609;
  }
#endif

#ifdef SCUMM_V3
  /* v3 has no sub-opcode: the sentence is queued (v2's immediate and print
   * forms below are v2 only) */
  if (sentence_stack.num_entries == CMD_STACK_SIZE) {
    fatal_error(ERR_CMD_STACK_OVERFLOW);
  }
  sentence_stack.verb[sentence_stack.num_entries]  = sentence_verb;
  sentence_stack.noun1[sentence_stack.num_entries] = sentence_noun1;
  sentence_stack.noun2[sentence_stack.num_entries] = sentence_noun2;
  sentence_stack.freeze[sentence_stack.num_entries] = 0;
  ++sentence_stack.num_entries;
}

#else
  uint8_t sub_opcode = read_byte();
  switch (sub_opcode) {
    case 0:
      // put sentence into cmd stack
      //debug_msg("  put sentence into sentence stack");
      //debug_out("  verb %d noun1 %d noun2 %d", sentence_verb, sentence_noun1, sentence_noun2);
      if (sentence_stack.num_entries == CMD_STACK_SIZE) {
        fatal_error(ERR_CMD_STACK_OVERFLOW);
      }
      sentence_stack.verb[sentence_stack.num_entries]  = sentence_verb;
      sentence_stack.noun1[sentence_stack.num_entries] = sentence_noun1;
      sentence_stack.noun2[sentence_stack.num_entries] = sentence_noun2;
      ++sentence_stack.num_entries;
      //debug_out("  verb %d, noun1 %d, noun2 %d, stacksize %d", sentence_verb, sentence_noun1, sentence_noun2, sentence_stack.num_entries);
      return;

    case 1:
    {
      // execute a sentence directly
      //debug_msg("  execute a sentence directly");

      uint8_t background = 0;
      if (sentence_verb == 0xfa) {
        background = 1;
        sentence_verb = 0xfd;
      }
      else if (sentence_verb == 0xfe) {
        // search for a non-global script (object or inventory) with given id
        uint8_t mask = PROC_TYPE_GLOBAL;
        uint8_t slot;
        if (sentence_noun1) {
          while ((slot = find_matching_running_script(mask, 0, sentence_noun1)) != 0xff)
            script_stop_slot(slot);
        }
        break;
      }
      else if (sentence_verb != 0xfd) {
        vm_write_var(VAR_CURRENT_VERB, sentence_verb);
        vm_write_var(VAR_CURRENT_NOUN1, sentence_noun1);
        vm_write_var(VAR_CURRENT_NOUN2, sentence_noun2);
      }
    
      script_execute_object_script(sentence_verb, sentence_noun1, background);
      break;
    }

    case 2:
      // debug_msg("  print sentence on screen");
      // prepare a new sentence for printing on screen
      vm_write_var(VAR_SENTENCE_VERB, sentence_verb);
      vm_write_var(VAR_SENTENCE_NOUN1, sentence_noun1);
      vm_write_var(VAR_SENTENCE_NOUN2, sentence_noun2);
      vm_print_sentence();
  }
  
}
#endif

static void get_object_at_position(void)
{
  varref_t var_idx = read_varref();
  uint8_t x = resolve_next_param8();
  uint8_t y = resolve_next_param8();
  uint16_t obj_id = vm_get_object_at(x, y);
  //debug_scr("object-at %d, %d is %d", x, y, obj_id);
  WRITE_VAR(var_idx, obj_id);
}

HSTATIC void walk_to_object(void)
{
  //debug_msg("Walk to object");
  uint8_t actor_id = resolve_next_param8();
  uint16_t obj_id = resolve_next_param16();
  actor_walk_to_object(actor_id, obj_id);
}

static void set_or_clear_pickupable(void)
{
  uint16_t obj_id = resolve_next_param16();
  if (opcode & 0x40) {
    //debug_scr("clear-pickupable %d", obj_id);
    vm_state.global_game_objects[obj_id] &= ~OBJ_CLASS_PICKUPABLE;
  }
  else {
    //debug_scr("set-pickupable %d", obj_id);
    vm_state.global_game_objects[obj_id] |= OBJ_CLASS_PICKUPABLE;
  }
}

/**
  * @brief Opcode 0x38: Jump if smaller
  *
  * Reads a variable index and a 16-bit value. If the value of the variable is
  * smaller than the value, the script will jump to the new pc. The offset is
  * signed two-complement and is a byte position relative to the opcode of the
  * script command following. An offset of 0 would therefore disable the
  * condition completely, as practically no jump will occur.
  * The value to compare with can either be a 16-bit constant value (if opcode
  * is 0x38) or a variable index (if opcode is 0xB8).
  *
  * Code section: code_script
  */
#ifndef SCUMM_V3
static void jump_if_smaller(void)
{
  //debug_msg("Jump if smaller");
  varref_t var_idx = read_varref();
  uint16_t value = resolve_next_param16();
  int16_t offset = read_word();
  if (READ_VAR(var_idx) < value) {
    pc += offset;
  }
}
#endif

/**
  * @brief Opcode 0x3A: Subtract
  *
  * Subtracts a value from a variable. The value can be either a 16-bit constant
  * or a variable index (if opcode is 0xBA). The variable to modify is read from
  * the script as the first parameter.
  *
  * Opcode 0x3A: VAR(PARAM1) -= PARAM2
  * Opcode 0xBA: VAR(PARAM1) -= VAR(PARAM2)
  *
  * Code section: code_script
  */
HSTATIC void subtract(void)
{
  //debug_msg("Subtract");
  varref_t var_idx = read_varref();
  WRITE_VAR(var_idx, READ_VAR_DIRECT(var_idx) - resolve_next_param16());
}

HS_INDY void wait_for_actor(void)
{
  //debug_msg("Wait for actor");
  uint8_t *from = pc - 1;           /* (the actor takes 1 byte, or as a v3 variable 2 or 4) */
  uint8_t actor_id = resolve_next_param8();
  uint8_t local_id = actors.local_id[actor_id];
  if (local_id == 0xff) {
    return;
  }

  uint8_t walk_state = local_actors.walking[local_id];
  if (walk_state != WALKING_STATE_FINISHED && walk_state != WALKING_STATE_STOPPED) {
    // if actor is still moving, we break the script for one cycle
    // but need to make sure we execute this opcode again
    // so we set the pc back to the opcode
    pc = from;
    break_script = 1;
  }
}

HSTATIC void stop_sound(void)
{
  //debug_msg("Stop sound");
  uint8_t sound_id = resolve_next_param8();

  if (use_sid_sounds) {
    c64_stop_sound(sound_id, C64SOUND_FLAG_SCRIPT);
  }
  else {
    sound_stop(sound_id);
  }
}

/* V2 elevation is a signed byte; V3 uses a signed 16-bit value. */
HSTATIC void get_actor_elevation(void)
{
  varref_t var_idx = read_varref();
  uint8_t actor_id = resolve_next_param8();
#ifdef SCUMM_V3
  WRITE_VAR(var_idx, (uint16_t)actors.v3[actor_id].elevation);
#else
  WRITE_VAR(var_idx, (int16_t)(int8_t)actors.elevation[actor_id]);
#endif
}

HSTATIC void get_actor_facing(void)
{
  varref_t var_idx = read_varref();
  uint8_t actor_id = resolve_next_param8();
  WRITE_VAR(var_idx, actors.dir[actor_id] & 3);
}

static void actor_elevation(void)
{
  uint8_t actor_id  = resolve_next_param8();
  uint8_t elevation = resolve_next_param8();
  //debug_out("act %d elev %d", actor_id, elevation);

  if (actors.elevation[actor_id] != elevation) {
    actors.elevation[actor_id] = elevation;
    if (actors.local_id[actor_id] != 0xff) {
      vm_update_actors();
    }
  }
}

static void jump_if_or_if_not_pickupable(void)
{
  jump_if_or_if_not_class_set(OBJ_CLASS_PICKUPABLE);
}


/**
  * @brief Opcode 0x40: Cutscene
  * 
  * Starts a cutscene. Certain aspects of the game state will be saved so that
  * it can be restored once the cutscene is over (eg. remembering the current room
  * so the scene can be restored after the cutscene).
  *
  * Code section: code_script
  */
#ifndef SCUMM_V3
static void cut_scene(void)
{
  //debug_msg("cut-scene");
  if (!(opcode & 0x80)) {
    vm_cut_scene_begin();
    vm_revert_sentence();
  }
  else {
    //debug_msg("end of cut-scene");
    vm_cut_scene_end();
  }
}
#endif

/**
  * @brief Opcode 0x42: Start script
  * 
  * Starts a new script. The script id is read from the script and the script
  * is started. The script will run in parallel to the current script.
  *
  * Variant opcodes: 0xC2
  *
  * Code section: code_script
  */
/// Is the running script global script id? (ScummVM's currentScriptSlotIs)
static uint8_t current_script_is(uint8_t script_id)
{
  return (vm_state.proc_type[active_script_slot] & PROC_TYPE_GLOBAL) &&
         vm_state.proc_script_or_object_id[active_script_slot] == script_id;
}

#ifdef GAME_LOOM
uint16_t loom_script_to_start(uint8_t script_id);
#endif
/* The opcode tables share dispatch and script-id decoding; arguments,
 * flags and game-specific compatibility remain version-specific. */
HSTATIC void start_script(void)
{
  uint8_t script_id = resolve_next_param8();
#ifdef SCUMM_V3
  read_word_vararg();
#ifdef GAME_LOOM
  {
    uint16_t fixed = loom_script_to_start(script_id);          /* v3_fixes.c */
    asm {                                    /* (its high byte: v3_args[0] when that is 0) */
        ldd     :fixed
        stb     :script_id
        tsta
        beq     @done
        ldx     _v3_args
        bne     @done
        sta     _v3_args+1
@done
    }
  }
#endif
#ifdef GAME_INDY3
  /* ScummVM, Trac#5709 (also in the original): script 106 can give the
   * 15 IQ points of puzzle 30 where puzzle 29's 10 are due (script 125's
   * arguments); var 115 != 2 is that case */
  if (script_id == 125 && current_script_is(106) && v3_read_var(115) != 2 &&
      v3_args_n >= 2) {
    v3_args[0] = 29;
    v3_args[1] = 10;
  }
#endif
  script_start_flags(script_id, opcode);
  v3_args_n = 0;                          /* script zero may not start */
#else
#ifndef GAME_MM

  if (script_id == 15 && VAR_DIRECT8(VAR_REAL_SELECTED_ROOM) == 45) {
    uint16_t use_copy_mask = BOOT_FLAG_VALID|BOOT_FLAG_USE_COPY;
    if (!((bootflags & use_copy_mask) == use_copy_mask)) {
      return;
    }
  }

#endif
#ifdef GAME_MM
  // ScummVM bug #2524: the door bell (script 87 sends Ted to the door) must
  // not take Ted away while he captures (88) or locks up (89) a kid.
  if (script_id == 87 && (vm_is_script_running(88) || vm_is_script_running(89))) {
    return;
  }
  // ScummVM bug #4556: once the lab has been stormed (variable 120), the
  // Purple Tentacle cutscene (155) would leave him in the lab for good.
  if (script_id == 155 && VAR_DIRECT8(120) == 1) {
    return;
  }
#endif
  script_start(script_id);
#endif
}

/* V2 keeps actor positions in display units; V3 stores logical pixels. */
HSTATIC void actor_x(void)
{
  varref_t var_idx = read_varref();
#ifdef SCUMM_V3
  uint16_t value = actor_or_object_pos(0);
  WRITE_VAR(var_idx, value);
#else
  uint8_t actor_id = resolve_next_param8();
  WRITE_VAR(var_idx, actors.x[actor_id]);
#endif
}

/**
  * @brief Opcode 0x44: Jump if smaller or equal
  *
  * Reads a variable index and a 16-bit value. If the value of the variable is
  * smaller or equal to the value, the script will jump to the new pc. The offset
  * is signed two-complement and is a byte position relative to the opcode of the
  * script command following. An offset of 0 would therefore disable the condition
  * completely, as practically no jump will occur.
  * The value to compare with can either be a 16-bit constant value (if opcode
  * is 0x44) or a variable index (if opcode is 0xC4).
  *
  * Variant opcodes: 0xC4
  *
  * Code section: code_script
  */
#ifndef SCUMM_V3
static void jump_if_smaller_or_equal(void)
{
  //debug_msg("Jump if smaller or equal");
  varref_t var_idx = read_varref();
  uint16_t value = resolve_next_param16();
  int16_t offset = read_word();
  if (READ_VAR(var_idx) <= value) {
    pc += offset;
  }
}
#endif

/**
  * @brief Opcode 0x46: Increment or decrement
  * 
  * Reads a variable index and increments or decrements the value of the variable.
  * If the opcode bit 7 is set, the variable is decremented, otherwise it is
  * incremented.
  *
  * Variant opcodes: 0xC6
  *
  * Code section: code_script
  */
HSTATIC void increment_or_decrement(void)
{
  //debug_msg("Increment variable");
  varref_t var_idx = read_varref();
  uint16_t value = READ_VAR(var_idx);
  if (opcode & 0x80) {
    WRITE_VAR(var_idx, value - 1);
  }
  else {
    WRITE_VAR(var_idx, value + 1);
  }
}

/**
  * @brief Opcode 0x48: Jump if not equal
  *
  * Reads a variable index and a 16-bit value. If the value of the variable is
  * not equal to the value, the script will jump to the new pc. The offset is
  * signed two-complement and is a byte position relative to the opcode of the 
  * script command following. An offset of 0 would therefore disable the 
  * condition completely, as practically no jump will occur.
  * The value to compare with can either be a 16-bit constant value (if opcode 
  * is 0x48) or a variable index (if opcode is 0xC8).
  * 
  * Code section: code_script
  */
HSTATIC void jump_if_not_equal(void)
{
  //debug_msg("Jump if not equal");
  varref_t var_idx = read_varref();
  uint16_t value = resolve_next_param16();
  int16_t offset = read_word();
#ifdef GAME_MONKEY
  /* ScummVM: script 120 (the map) doesn't refuse in Meathook's house (room
   * 37: a fatal error follows, local script 207 not found) or on the Hook
   * Isle shore (48), as it does in room 29 */
  if (value == 29 && var_idx == VAR_SELECTED_ROOM && current_script_is(120)) {
    uint8_t room = VAR_DIRECT8(VAR_SELECTED_ROOM);
    if (room == 37 || room == 48) {
      value = room;
    }
  }
#endif
  if (READ_VAR(var_idx) != value) {
    pc += offset;
  }
}

/**
  * @brief Opcode 0x4A: Chain script
  *
  * Reads a script id and chains the script. The current script will be stopped
  * immediately and the new script will be started. The new script will run 
  * instead of the current script in the same script slot. The new script resource
  * will be loaded and the new script will be started. The script resource will 
  * be mapped already at the end of this function and the PC will be set to the
  * beginning of the new script. Therefore, when returning from this function,
  * the new script will be executed from the beginning. The old script resource 
  * is deactivated and marked free to override if needed.
  *
  * Variant opcodes: 0xCA
  *
  * Code section: code_script
  */
#ifndef SCUMM_V3
void chain_script(void)
{
  uint8_t next = resolve_next_param8();
  uint8_t current = vm_state.proc_script_or_object_id[active_script_slot];
  if (script_is_room_object_script(active_script_slot)) fatal_error(ERR_CHAINING_ROOM_SCRIPT);
  script_stop(current);
  script_start(next);
  break_script = 1;
}
#endif

/**
  * @brief Opcode 0x4C: wait-for-sentence or pseudo-room
  */
HSTATIC void wait_for_sentence_else_psuedo_room(void)
{
  if (!(opcode & 0x80)) {
    // wait-for-sentence opcode
#ifdef SCUMM_V3
    if (!sentence_busy_v3()) {
#else
    if (sentence_stack.num_entries == 0 && !vm_is_script_running(SCRIPT_ID_SENTENCE)) {
#endif
      return;
    }

    --pc;
    break_script = 1;
  }
  else {
    // pseudo-room opcode
    uint8_t real_room_idx = read_byte();
    uint8_t pseudo_room_idx;
    while ((pseudo_room_idx = read_byte()) != 0) {
      if (pseudo_room_idx >= 0x80) {
        vm_state.pseudo_room_map[pseudo_room_idx & 0x7F] = real_room_idx;
      }
    }
  }
}

/**
  * @brief Opcode 0x4F: Jump if object not active
  *
  * Reads an object id and a signed offset. If the object is not active, the script
  * will jump to the new pc. The offset is signed two-complement and is a byte
  * position relative to the opcode of the script command following. An offset of 0
  * would therefore disable the condition completely, as practically no jump will occur.
  *
  * The object active state is relevant for screen rendering (used for showing/hiding
  * an object).
  *
  * Variant opcodes: 0xCF
  *
  * Code section: code_script
  */
static void jump_if_object_active_or_not_active(void)
{
  //debug_msg("Jump if object not active");
  uint16_t obj_id = resolve_next_param16();
  int16_t offset = read_word();
  if (opcode & 0x40) {
    if ((vm_state.global_game_objects[obj_id] & OBJ_STATE) == 0) {
      //debug_scr("jump if object %d not active", obj_id);
      pc += offset;
    }
  }
  else {
    if (vm_state.global_game_objects[obj_id] & OBJ_STATE) {
      //debug_scr("jump if object %d active", obj_id);
      pc += offset;
    }
  }
}

HSTATIC void pick_up_object(void)
{
  uint16_t obj_id = resolve_next_param16();
  //debug_scr("pick-up-object %d", obj_id);

  if (obj_id == 0xffff) {
    goto pickup_finished;
  }

  if (inv_object_available(obj_id)) {
    return;                             /* already carried: leave its owner */
  }

  uint8_t local_object_id = vm_get_local_object_id(obj_id);
  if (local_object_id == 0xff) {
    goto pickup_finished;
  }

  inv_add_object(local_object_id);

  uint8_t *game_object = &vm_state.global_game_objects[obj_id];
  *game_object &= 0xf0; // clear object owner
  *game_object |= OBJ_STATE | OBJ_CLASS_UNTOUCHABLE | VAR_DIRECT8(VAR_SELECTED_ACTOR);
  vm_update_bg();
  vm_update_actors();
  vm_update_inventory();

pickup_finished:
#ifdef SCUMM_V3
  if (obj_id && obj_id != 0xffff && inv_object_available(obj_id)) {
    v3_obj_set_byte(obj_id, V3_OBJ_OWNER_STATE,
                    (uint8_t)((1 << 4) | (VAR_DIRECT8(VAR_SELECTED_ACTOR) & 0x0f)));
    v3_obj_put_class(obj_id, 24, 1);
#ifdef INV_SCRIPT
    inventory_script_v4(1);
#endif
  }
#endif
  return;
}

HSTATIC void camera_follows_actor(void)
{
  //debug_msg("Camera follows actor");
  uint8_t actor_id = resolve_next_param8();
  vm_set_camera_follow_actor(actor_id);
#ifdef INV_SCRIPT
  inventory_script_v4(0);
#endif
}

HSTATIC void new_name_of(void)
{
  uint16_t obj_id = resolve_next_param16();

#ifdef SCUMM_V3
  /* (Monkey Island's longest has 32 letters; and one has a number, which may
   * have a 0 in it: "{V194} pieces of eight", Indy 3's "money ({V246} Marks)") */
  char new_name[OBJECT_NAME_MAX];
  read_name(new_name, new_name + sizeof new_name - 8);
#else
  char new_name[32];
  read_null_terminated_string(new_name);
#endif

  vm_set_object_name(obj_id, new_name);
  vm_update_inventory();
#ifdef INV_SCRIPT
  inventory_script_v4(0);
#endif
}

HSTATIC void actor_moving(void)
{
  varref_t var_idx = read_varref();
  uint8_t actor_id = resolve_next_param8();
  uint8_t local_id = actors.local_id[actor_id];
  uint8_t moving   = local_id == 0xff ? 0 : local_actors.walking[local_id];
  /* FINISHED has completed the walk; STOPPED is reached on the next tick. */
  if (moving == WALKING_STATE_FINISHED) {
    moving = 0;
  }
  WRITE_VAR(var_idx, moving);
}

/**
  * @brief Opcode 0x58: Begin override or print ego
  * 
  * Function is called for both opcodes 0x58 and 0xd8 (0x58 | 0x80).
  * Forward to the correct function depending on the opcode.
  *
  * Variant opcodes: 0xd8
  *
  * Code section: code_script
  */
#ifndef SCUMM_V3
void begin_override_or_say_line_selected_actor(void)
{
  if (!(opcode & 0x80)) {
    begin_override();
  }
  else {
    say_line_with_actor(VAR_DIRECT8(VAR_SELECTED_ACTOR));
  }
}
#endif

/**
  * @brief Opcode 0x58: Begin override
  * 
  * Enables the user to override the currently running cutscene.
  * The goto command that will be executed is directly following, and is stored
  * in the override_pc variable. This is used to jump to the next opcode after
  * the cutscene has been overridden.
  *
  * The begin_override opcode is skipping the goto command that is following it.
  *
  * Code section: code_script
  */
static void begin_override(void)
{
  //debug_msg("Begin override");
  vm_begin_override();
  pc += 3; // Skip the jump command
}


/**
  * @brief Opcode 0x5A: Add
  * 
  * Adds a value to a variable. The value can be either a 16-bit constant
  * or a variable index (if opcode is 0xDA). The variable to modify is read from
  * the script as the first parameter.
  *
  * Opcode 0x5A: VAR(PARAM1) += PARAM2
  * Opcode 0xDA: VAR(PARAM1) += VAR(PARAM2)
  *
  * Code section: code_script
  */
HSTATIC void add(void)
{
  //debug_msg("Add");
  varref_t var_idx = read_varref();
  WRITE_VAR(var_idx, READ_VAR_DIRECT(var_idx) + resolve_next_param16());
}

/**
  * @brief Opcode 0x60: Cursor opcode
  * 
  * Reads the cursor state and the state of the interface. The cursor state
  * is stored in VAR_CURSOR_STATE and the interface state is stored in state_iface.
  *
  * The lower 8 bits of the parameter are the cursor state, the upper 8 bits
  * are the interface state. If cursor state is 0, the cursor is not changed.
  *
  * Code section: code_script
  */
static void cursor(void)
{
  uint16_t param = resolve_next_param16();
  if (param & 0xff) {
    CURSOR_STATE_SET(param & 0xff);
  }
  vm_change_ui_flags(U8(param >> 8));
  //debug_scr("cursor cursor-state %x ui-flags %x", param & 0xff, param >> 8);
}

HSTATIC void stop_script(void)
{
  uint8_t script_id = resolve_next_param8();
  //debug_scr("stop-script %d", script_id);
#if defined(GAME_MM) && !defined(SCUMM_V3)
  // ScummVM bug #4112: entering the lab (room 4; its entry script 163 stops
  // 143) while Dr. Fred has the power off for the Zom-B-Matic would leave it
  // off for good: the power (object 157) goes back on.
  if (script_id == 143 && VAR_DIRECT8(VAR_SELECTED_ROOM) == 4 &&
      vm_is_script_running(143) && current_script_is(163)) {
    vm_state.global_game_objects[157] &= (uint8_t)~OBJ_STATE;
  }
  // ScummVM bug #1529: room 26's exit script must not stop script 116 when
  // the room is left because a kid is being locked up (89). Room scripts run
  // as script $FFFF, and the room variable is still 26 while it runs.
  if (script_id == 116 && VAR_DIRECT8(VAR_SELECTED_ROOM) == 26 &&
      !(vm_state.proc_type[active_script_slot] & PROC_TYPE_GLOBAL) &&
      vm_state.proc_script_or_object_id[active_script_slot] == 0xff &&
      vm_state.proc_object_id_msb[active_script_slot] == 0xff &&
      vm_is_script_running(89)) {
    return;
  }
#endif
  if (script_id == 0) {
    script_stop_slot(active_script_slot);
  }
  else {
    script_stop(script_id);
  }
}

HSTATIC void closest_actor(void)
{
  varref_t var_idx = read_varref();
  uint16_t actor_or_object_id = resolve_next_param16();

  uint8_t cur_actor        = VAR_DIRECT8(VAR_ACTOR_RANGE_MAX);
  uint8_t min_actor        = VAR_DIRECT8(VAR_ACTOR_RANGE_MIN);
  uint8_t closest_actor    = 0xff;
  proximity_t closest_distance = 0xff;

  uint8_t room_id = vm_get_actor_or_object_room(actor_or_object_id);
  if (room_id != 0xff) {
    for (;;) {
      if (cur_actor < NUM_ACTORS && actors.room[cur_actor] == room_id) {
        proximity_t distance = vm_calc_proximity(actor_or_object_id, cur_actor);
        if (distance < closest_distance) {
          closest_distance = distance;
          closest_actor    = cur_actor;
        }
      }
      /* Avoid wrapping an 8-bit counter when the minimum is zero. */
      if (cur_actor <= min_actor) {
        break;
      }
      --cur_actor;
    }
  }

  WRITE_VAR(var_idx, closest_actor);
}

static void lock_or_unlock(void)
{
  uint16_t obj_id = resolve_next_param16();
  if (opcode & 0x40) {
    //debug_scr("unlock-object %d", obj_id);
    vm_state.global_game_objects[obj_id] &= ~OBJ_CLASS_LOCKED;
  }
  else {
    //debug_scr("lock-object %d", obj_id);
    vm_state.global_game_objects[obj_id] |= OBJ_CLASS_LOCKED;
  }
}

HSTATIC void script_running(void)
{
  varref_t var_idx = read_varref();
  uint8_t script_id = resolve_next_param8();
  //debug_scr("VAR[%d] = script-running %d", var_idx, script_id);
  if (vm_is_script_running(script_id)) {
    WRITE_VAR(var_idx, 1);
  }
  else {
    WRITE_VAR(var_idx, 0);
  }
}

#ifndef SCUMM_V3
static void preposition(void)
{
  varref_t var_idx = read_varref();
  uint16_t obj_id = resolve_next_param16();

  SAVE_DS_AUTO_RESTORE
  uint8_t preposition = 0xff;
  struct object_code *obj_hdr = vm_get_object_hdr(obj_id);
  if (obj_hdr != NULL) {
    preposition = obj_hdr->walk_to_y_and_preposition >> 5;
  }

  WRITE_VAR(var_idx, preposition);
}
#endif

static void no_operation(void)
{
}

HSTATIC void lights(void)
{
  uint8_t x = resolve_next_param8();
  uint8_t y = read_byte();
  uint8_t z = read_byte();

  if (!z) {
    //debug_scr("lights are %d", x);
    //debug_out("lights %d", x);
    // if (x == 0) {
    //   x = 12;
    // }
    if (LIGHTS_VALUE() != x) {
      LIGHTS_SET(x);
      vm_update_bg();
      vm_update_actors();
      vm_update_flashlight();
    }
  }
  else if (z == 1) {
    vm_state.flashlight_width  = x;
    vm_state.flashlight_height = y;
    vm_update_flashlight();
    //debug_out("flashlight %d %d", x, y);
  }
}

HSTATIC void actor_costume(void)
{
  varref_t var_idx = read_varref();
  uint8_t actor_id = resolve_next_param8();
  WRITE_VAR(var_idx, actors.costume[actor_id]);
}

/**
  * @brief Opcode 0x72: current-room
  *
  * Switches the scene to a new room. The room number is read from the script.
  * The new room is activated immediately and a screen update is requested.
  * 
  * Code section: code_script
  */
HS_INDY void current_room(void)
{
  uint8_t room_no = resolve_next_param8();
  vm_set_current_room(room_no);
  //debug_scr("current-room %d", room_no);
}

/** 
  * @brief Opcode 0x78: Jump if greater or equal
  *
  * Reads a variable index and a 16-bit value. If the value of the variable is
  * greater or equal to the value, the script will jump to the new pc. The offset
  * is signed two-complement and is a byte position relative to the opcode of the
  * script command following. An offset of 0 would therefore disable the condition
  * completely, as practically no jump will occur.
  * The value to compare with can either be a 16-bit constant value (if opcode
  * is 0x78) or a variable index (if opcode is 0xF8).
  *
  * Variant opcodes: 0xF8
  *
  * Code section: code_script
  */
#ifndef SCUMM_V3
static void jump_if_greater_or_equal(void)
{
  //debug_msg("Jump if greater or equal");
  varref_t var_idx = read_varref();
  uint16_t value = resolve_next_param16();
  int16_t offset = read_word();
  if (READ_VAR(var_idx) >= value) {
    pc += offset;
  }
}
#endif

#ifndef SCUMM_V3
static void verb(void)
{
  uint8_t verb_id = read_byte();

  if (!verb_id) {
    // delete verb
    uint8_t slot = resolve_next_param8();
    //debug_scr("delete-verb %d", slot);
    vm_verb_delete(slot);
    return;
  }
  
  if (verb_id == 0xff) {
    uint8_t id = read_byte();
    uint8_t mode = read_byte();
    for (uint8_t i = 0; i < MAX_VERBS; ++i) {
      if (vm_state.verbs.id[i] == id) {
        /* V2 saves predate verb modes; zero means enabled in those saves. */
        vm_state.verbs.state[i] = mode == 0 ? 1 : (mode == 1 ? 0 : mode);
        vm_update_verbs();
        break;
      }
    }
    return;
  }

  // add verb
  uint8_t x = read_byte();
  uint8_t y = read_byte();
  uint8_t slot = resolve_next_param8();
  pc += 1; // skip next byte, seems to be unused
  char name[80];
  read_null_terminated_string(name);
  vm_verb_new(slot, verb_id, x, y, name);
}
#endif

HSTATIC void actor_box(void)
{
  varref_t var_idx = read_varref();
  uint8_t actor_id = resolve_next_param8();
  WRITE_VAR(var_idx, actor_get_walkbox(actor_id));
}

HSTATIC void sound_running(void)
{
  varref_t var_idx = read_varref();
  uint8_t sound_id = resolve_next_param8();
  if (use_sid_sounds) {
    WRITE_VAR(var_idx, c64_sound_is_playing(sound_id, C64SOUND_FLAG_SCRIPT));
  }
  else {
    WRITE_VAR(var_idx, sound_is_playing(sound_id));
  }
}

/**
  * @brief Error handler for unimplemented opcodes.
  * 
  * Code section: code_script
  */
HSTATIC void unimplemented_opcode(void)
{
  debug_out("Unimplemented opcode: %x at %x", opcode, (uint16_t)(pc - 1));
  fatal_error(ERR_UNKNOWN_OPCODE);
}



