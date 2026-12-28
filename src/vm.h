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

#ifndef GAME_MM
#include "index.h"
#endif
#include "util.h"
#include <stdint.h>
#ifndef GAME_MM

#define BOOT_FLAG_VALID     0x8000
#define BOOT_FLAG_USE_SID   0x0001
#define BOOT_FLAG_USE_COPY  0x0100
#endif

#define NUM_SCRIPT_SLOTS     20
#if defined(GAME_INDY3) || defined(GAME_MONKEY)
#define MAX_OBJECTS          64    /* (Indy 3's room 88 holds 64, Monkey's 15 63) */
#else
#define MAX_OBJECTS          55
#endif
#if defined(GAME_MONKEY) && !defined(GAME_PASS)
/* The game makes 50 different verbs and deletes none, the last ("Hypnotize")
 * in the fight for the idol; slot 0 is unused (check_limits.py counts them) */
#define MAX_VERBS            51
#elif defined(GAME_MONKEY)
/* Monkey's verb script sets up 28 by itself, then inventory and dialogue
 * lines (ScummVM allows 100); slot 0 is unused */
#define MAX_VERBS            50
#elif defined(GAME_INDY3)
/* Indy 3 keeps its commands, inventory lines and dialogue choices in up to
 * 41 slots at once (ScummVM allows 100); slot 0 is unused */
#define MAX_VERBS            44
#else
#define MAX_VERBS            22
#endif
#define MAX_INVENTORY        80
#define CMD_STACK_SIZE        6
#define WATCHDOG_TIMEOUT     30

enum {
#ifdef GAME_MM
  LANG_EN,
  LANG_DE,
  LANG_COUNT
};

enum {
#endif
  // bits 0-2 reserved for process state
  PROC_STATE_FREE              = 0,
  PROC_STATE_RUNNING           = 1,
  PROC_STATE_WAITING_FOR_TIMER = 2,
#ifdef GAME_MM
  PROC_STATE_WAITING_FOR_CHILD = 3,
  // flags (bits 3-7)
#else
  // flags (bits 3-7)
  PROC_FLAGS_REUSED_LAST_CYCLE = 0x40,
#endif
  PROC_FLAGS_FROZEN            = 0x80,
#ifdef SCUMM_V3
  PROC_FLAGS_V3_FREEZE_COUNT = 0x78,
  PROC_FLAGS_V3_FREEZE_STEP  = 0x08,
#endif
};

enum {
  PROC_TYPE_GLOBAL       = 0x01,
  PROC_TYPE_BACKGROUND   = 0x02,
  PROC_TYPE_REGULAR_VERB = 0x04,
  PROC_TYPE_INVENTORY    = 0x08,
#ifdef SCUMM_V3
  PROC_TYPE_FREEZE_RESISTANT = 0x10,
  PROC_TYPE_RECURSIVE    = 0x20,
  /* v3: a global-numbered script that lives in the room resource (ids from
   * V3_FIRST_LOCAL_SCRIPT), so it ends with the room */
  PROC_TYPE_LOCAL        = 0x40
#ifdef SCUMM_V3
  , PROC_TYPE_DIDEXEC    = 0x80     /* ran this cycle (ScummVM didexec) */
#endif
#endif
};

#ifdef SCUMM_V3
#define SCRIPT_IS_LOCAL(slot) (vm_state.proc_type[slot] & PROC_TYPE_LOCAL)
#else
#define SCRIPT_IS_LOCAL(slot) 0
#endif
/* the scripts of the room and its objects; in v4 not those of things carried
 * (ScummVM killScriptsAndResources: a page one reads is a room) */
#ifdef SCUMM_V4
#define SCRIPT_ENDS_WITH_ROOM(slot) ((vm_state.proc_type[slot] & (PROC_TYPE_GLOBAL | PROC_TYPE_INVENTORY)) == 0 || \
                                     SCRIPT_IS_LOCAL(slot))
#else
#define SCRIPT_ENDS_WITH_ROOM(slot) (script_is_room_object_script(slot) || SCRIPT_IS_LOCAL(slot))
#endif

enum {
  INPUT_EVENT_VERB_SELECT     = 1,
  INPUT_EVENT_SCENE_CLICK     = 2,
  INPUT_EVENT_INVENTORY_CLICK = 3,
  INPUT_EVENT_KEYPRESS        = 4,
  INPUT_EVENT_SENTENCE_CLICK  = 5   // seems to be only relevant for Zak McKracken
};

#ifdef SCUMM_V3
/* The variables the engine itself reads or writes, as ScummVM numbers them
 * for v3 (vars.cpp, ScummEngine::setupScummVars). Camera limits and the
 * mouse are in pixels, as the scripts see them. */
enum {
  VAR_CURRENT_KEY = 0,       /* VAR_KEYPRESS */
  VAR_SELECTED_ACTOR = 1,    /* VAR_EGO */
  VAR_CAMERA_X = 2,
  VAR_MESSAGE_GOING = 3,     /* VAR_HAVE_MSG */
  VAR_SELECTED_ROOM = 4,
  VAR_OVERRIDE_HIT = 5,
  VAR_MACHINE_SPEED = 6,
  VAR_NUMBER_OF_ACTORS = 8,
  VAR_CURRENT_LIGHTS = 9,    /* v5's, which v3 inherits: 11 on, 12 flashlight */
  VAR_TMR_1 = 11,
  VAR_TMR_2 = 12,
  VAR_TMR_3 = 13,
  VAR_MUSIC_TIMER = 14,
  VAR_ACTOR_RANGE_MIN = 15,
  VAR_ACTOR_RANGE_MAX = 16,
  VAR_CAMERA_MIN = 17,
  VAR_CAMERA_MAX = 18,
  VAR_TIMER_NEXT = 19,
  VAR_SCENE_CURSOR_X = 20,   /* VAR_VIRT_MOUSE_X */
  VAR_SCENE_CURSOR_Y = 21,
  VAR_REAL_SELECTED_ROOM = 22,   /* VAR_ROOM_RESOURCE */
  VAR_LAST_SOUND = 23,
  VAR_OVERRIDE_KEY = 24,     /* VAR_CUTSCENEEXIT_KEY */
  VAR_ACTOR_TALKING = 25,    /* VAR_TALK_ACTOR */
  VAR_ENTRY_SCRIPT = 28,
  VAR_ENTRY_SCRIPT2 = 29,
  VAR_EXIT_SCRIPT = 30,
  VAR_EXIT_SCRIPT2 = 31,
  VAR_VERB_SCRIPT = 32,
  VAR_SENTENCE_SCRIPT = 33,
  VAR_CHARINC = 37,
  VAR_MOUSE_X = 44,
  VAR_MOUSE_Y = 45,
  VAR_TIMER = 46,
  VAR_TIMER_TOTAL = 47
};

/* ScummVM setupScumm: v3 and v4 have 13 actors whatever variable 8 holds
 * (scripts may write it; Loom's second intro room runs with it large) */
#define VM_ACTOR_COUNT 13
#else
enum {
  VAR_SELECTED_ACTOR = 0,
  VAR_CAMERA_X = 2,
  VAR_MESSAGE_GOING = 3,
  VAR_SELECTED_ROOM = 4,
  VAR_OVERRIDE_HIT = 5,
  VAR_MACHINE_SPEED = 6,
  VAR_MSGLEN = 7,
  VAR_CURRENT_VERB = 8,
  VAR_CURRENT_NOUN1 = 9,
  VAR_CURRENT_NOUN2 = 10,
  VAR_NUMBER_OF_ACTORS = 11,
  VAR_CURRENT_LIGHTS = 12,
#ifndef GAME_MM
  VAR_MUSIC_TIMER = 17,
#endif
  VAR_VALID_VERB = 18,
  VAR_ACTOR_RANGE_MIN = 19,
  VAR_ACTOR_RANGE_MAX = 20,
  VAR_CURSOR_STATE = 21,
  VAR_CAMERA_MIN = 23,
  VAR_CAMERA_MAX = 24,
  VAR_TIMER_NEXT = 25,
  VAR_SENTENCE_VERB = 26,
  VAR_SENTENCE_NOUN1 = 27,
  VAR_SENTENCE_NOUN2 = 28,
  VAR_SENTENCE_PREPOSITION = 29,
  VAR_SCENE_CURSOR_X = 30,
  VAR_SCENE_CURSOR_Y = 31,
  VAR_INPUT_EVENT = 32,
  VAR_SELECTED_VERB = 33,
  VAR_CLICKED_NOUN = 35,
#ifndef GAME_MM
  VAR_REAL_SELECTED_ROOM = 36,
  VAR_LAST_SOUND = 37,
#endif
  VAR_DEFAULT_VERB = 38,
  VAR_CURRENT_KEY = 39,
  VAR_OVERRIDE_KEY = 40,
  VAR_ACTOR_TALKING = 41   // ScummVM v2: VAR_TALK_ACTOR; 0: nobody
};
#define VM_ACTOR_COUNT VAR_DIRECT8(VAR_NUMBER_OF_ACTORS)
#endif

enum {
  OBJ_CLASS_PICKUPABLE  = 0x10,
  OBJ_CLASS_UNTOUCHABLE = 0x20,
  OBJ_CLASS_LOCKED      = 0x40,
  // SCUMM defines different meanings for the state bit
  // 0: HERE, CLOSED, R-OPEN,   OFF, R-GONE
  // 1: GONE, OPEN,   R-CLOSED, ON,  R-HERE
  OBJ_STATE             = 0x80
};

enum {
  SCRIPT_ID_SENTENCE = 2,
  SCRIPT_ID_INPUT_EVENT = 4
};

enum {
  CAMERA_STATE_FOLLOW_ACTOR = 1,
  CAMERA_STATE_MOVE_TO_TARGET_POS = 2,
  CAMERA_STATE_MOVING = 4
};

enum {
  SCREEN_UPDATE_BG         = 0x01,
  SCREEN_UPDATE_FLASHLIGHT = 0x02,
  SCREEN_UPDATE_ACTORS     = 0x04,
  SCREEN_UPDATE_DIALOG     = 0x08,
  SCREEN_UPDATE_VERBS      = 0x10,
  SCREEN_UPDATE_SENTENCE   = 0x20,
  SCREEN_UPDATE_INVENTORY  = 0x40
};

enum {
  UI_FLAGS_APPLY_FREEZE     = 0x01,
	UI_FLAGS_APPLY_CURSOR     = 0x02,
	UI_FLAGS_APPLY_INTERFACE  = 0x04,
	UI_FLAGS_ENABLE_FREEZE    = 0x08,
	UI_FLAGS_ENABLE_CURSOR    = 0x10,
	UI_FLAGS_ENABLE_SENTENCE  = 0x20,
	UI_FLAGS_ENABLE_INVENTORY = 0x40,
	UI_FLAGS_ENABLE_VERBS     = 0x80
};

enum {
  VERB_STATE_DELETED = 0x80
};

enum {
  VM_FLAGS_RESET_RESTART     = 0x01,
  VM_FLAGS_RESET_LOADED_GAME = 0x02,
  VM_FLAGS_DEBUG_SCRIPTS     = 0x04
};

struct verb {
#ifdef SCUMM_V3
  uint8_t color[MAX_VERBS], hicolor[MAX_VERBS], dimcolor[MAX_VERBS];
  uint8_t key[MAX_VERBS], center[MAX_VERBS], bkcolor[MAX_VERBS];
  uint8_t saveid[MAX_VERBS], sstate[MAX_VERBS];   /* saveRestoreVerbs */
#endif
  uint8_t  id[MAX_VERBS];
  uint8_t  state[MAX_VERBS];
  uint8_t  x[MAX_VERBS];
  uint8_t  y[MAX_VERBS];
  uint8_t  len[MAX_VERBS];
  char    *name[MAX_VERBS];
};

/* Object headers keep the game's byte order (little-endian): an object
 * image that runs past its data reads on into them, as in the original, so
 * the disk builder leaves them alone. Read their 16-bit fields with these. */
#define LE16(v)      ((uint16_t)(((uint16_t)(v) << 8) | ((uint16_t)(v) >> 8)))
#define OBJ_ID(o)    LE16((o)->id)
#define OBJ_SIZE(o)  LE16((o)->chunk_size)

/* LFL rooms are normalised by the loader. */
#define V3_RESOURCE_WORD(v) ((uint16_t)(v))

#ifdef SCUMM_V3
/* v3 (old bundle) object code header, as the games have it: the walk-to
 * position is two little-endian words in pixels, the direction and the
 * height share byte 15 and the name offset is byte 16 (the verb table
 * follows at 17). */
struct object_code {
  uint16_t chunk_size;
  uint8_t  unused1;
  uint8_t  unused2;
  uint16_t id;
  uint8_t  classes;
  uint8_t  pos_x;
  uint8_t  pos_y_and_parent_state;
  uint8_t  width;
  uint8_t  parent;
  uint8_t  walk_x_lo, walk_x_hi;
  uint8_t  walk_y_lo, walk_y_hi;
  uint8_t  height_and_actor_dir;
  uint8_t  name_offset;
};
#define OBJ_WALK_X(o) ((int16_t)((uint16_t)(o)->walk_x_lo | ((uint16_t)(o)->walk_x_hi << 8)))
#define OBJ_WALK_Y(o) ((int16_t)((uint16_t)(o)->walk_y_lo | ((uint16_t)(o)->walk_y_hi << 8)))
#else
struct object_code {
  uint16_t chunk_size;
  uint8_t  unused1;
  uint8_t  unused2;
  uint16_t id;
  uint8_t  classes;
  uint8_t  pos_x;
  uint8_t  pos_y_and_parent_state;
  uint8_t  width;
  uint8_t  parent;
  uint8_t  walk_to_x;
  uint8_t  walk_to_y_and_preposition;
  uint8_t  height_and_actor_dir;
  uint8_t  name_offset;
};
#endif

struct vm
{
#ifdef SCUMM_V3
  uint8_t global_game_objects[1000];     /* V3_NUM_OBJECTS */
#elif defined(GAME_MM)
  uint8_t global_game_objects[780];
#else
  uint8_t global_game_objects[NUM_GAME_OBJECTS];
#endif
  uint8_t variables_lo[256];
  uint8_t variables_hi[256];

  uint8_t message_speed;

  uint8_t num_actor_palettes;

#ifdef GAME_MM
  /* Retained serialized legacy MM fields; the runtime scheduler scans slots. */
  uint8_t  num_active_proc_slots;
  uint8_t  proc_slot_table[NUM_SCRIPT_SLOTS];
#endif
  uint8_t  proc_script_or_object_id[NUM_SCRIPT_SLOTS];
  uint8_t  proc_object_id_msb[NUM_SCRIPT_SLOTS];
  uint8_t  proc_state[NUM_SCRIPT_SLOTS];
#ifdef GAME_MM
  uint8_t  proc_parent[NUM_SCRIPT_SLOTS];
#endif
  uint8_t  proc_type[NUM_SCRIPT_SLOTS];
  uint16_t proc_pc[NUM_SCRIPT_SLOTS];
  int32_t  proc_wait_timer[NUM_SCRIPT_SLOTS];

  // cutscene backup data
#ifdef GAME_MM
  uint8_t cs_room;
#else
  uint8_t reserved1;
#endif
  int8_t cs_cursor_state;
  uint8_t cs_ui_state;
  uint8_t cs_camera_state;
  uint8_t cs_proc_slot;
  uint16_t cs_override_pc;

  // verb data
  struct verb verbs;

  // mapping of pseudo rooms
  uint8_t pseudo_room_map[128];

  uint8_t             inv_num_objects;
  struct object_code *inv_objects[MAX_INVENTORY];
  /* The camera, for saved games (0 in saves made before it was kept). */
  uint8_t             saved_camera_x;
  uint8_t             saved_camera_follow;    /* actor | $80 while following */

  uint8_t             flashlight_width;
  uint8_t             flashlight_height;
};

extern struct vm        vm_state;
extern uint8_t          vm_flags;
extern char             message_buffer[256];
extern uint8_t          message_color;
extern char            *print_message_ptr;
extern uint8_t         print_message_num_chars;
extern uint8_t          room_width_chars;
extern volatile uint8_t script_watchdog;
extern uint8_t          ui_state;
extern uint8_t          camera_state;
extern uint8_t room_reload;
#ifdef SCUMM_V3
extern int8_t           v3_userput;   /* > 0: clicks and keys count */
#endif
extern uint16_t         camera_x;
extern uint16_t         camera_target;
extern uint8_t          active_script_slot;
extern uint8_t          proc_res_slot[NUM_SCRIPT_SLOTS];
#ifdef GAME_MM
#endif
extern uint8_t          lang;
extern uint8_t          restart_key_yes;
extern uint8_t          room_res_slot;
extern uint8_t          obj_page[MAX_OBJECTS];
extern uint8_t          obj_offset[MAX_OBJECTS];
extern uint16_t         obj_id[MAX_OBJECTS];
extern uint8_t          inventory_pos;
extern uint8_t          last_selected_actor;
extern uint8_t          use_sid_sounds;
#ifndef GAME_MM

extern uint8_t          debug_scripts;

extern uint8_t          game_paused;
extern uint16_t         bootflags;
#endif

struct sentence_stack_t {
  uint8_t  num_entries;
  uint8_t  verb[CMD_STACK_SIZE];
  uint16_t noun1[CMD_STACK_SIZE];
  uint16_t noun2[CMD_STACK_SIZE];
#ifdef SCUMM_V3
  uint8_t  freeze[CMD_STACK_SIZE];   /* freezeScripts' count: a frozen sentence waits (ScummVM's freezeCount) */
#endif
};
extern struct sentence_stack_t sentence_stack;

void vm_init(void);
__task void vm_mainloop(void);
#ifndef GAME_MM
void vm_print_slots(void);
#endif
uint8_t vm_get_proc_state(uint8_t slot);
uint8_t vm_get_active_proc_state_and_flags(void);
void vm_change_ui_flags(uint8_t flags);
void vm_set_current_room(uint8_t room_no);
/* where an object's script for a verb starts, from the object's start */
#ifdef SCUMM_V3
typedef uint16_t verb_offset_t;
#else
typedef uint8_t verb_offset_t;
#endif
verb_offset_t vm_get_room_object_script_offset(uint8_t verb, uint8_t local_object_id, uint8_t is_inventory);
void vm_set_script_wait_timer(int32_t negative_ticks);
void vm_cut_scene_begin(void);
void vm_cut_scene_end(void);
void vm_begin_override(void);
#ifdef GAME_MM
void vm_costume_init();
#endif
uint8_t vm_is_player(uint8_t actor_id);
void vm_stop_talking(void);
void vm_say_line(uint8_t actor_id);
uint8_t vm_get_first_script_slot_by_script_id(uint8_t script_id);
uint8_t vm_is_script_running(uint8_t script_id);
void vm_update_bg(void);
void vm_update_flashlight(void);
void vm_update_actors(void);
void vm_update_verbs(void);
void vm_update_sentence(void);
void vm_update_inventory(void);
struct object_code *vm_get_object_hdr(uint16_t global_object_id);
struct object_code *vm_get_room_object_hdr(uint16_t global_object_id);
uint16_t vm_get_object_at(uint8_t x, uint8_t y);
uint8_t vm_get_object_position(uint16_t global_object_id, uint8_t *x, uint8_t *y);
void vm_set_object_name(uint16_t global_object_id, const char *name);
char *vm_append_object_name(uint16_t global_object_id, char *str);
uint8_t vm_get_local_object_id(uint16_t global_object_id);
uint8_t vm_get_actor_or_object_room(uint16_t actor_or_object_id);
#ifdef SCUMM_V3
typedef uint16_t proximity_t;          /* pixels */
#else
typedef uint8_t proximity_t;
#endif
#ifdef SCUMM_V3
uint16_t vm_position_v3(uint16_t id, uint8_t want_y);
#endif
proximity_t vm_calc_proximity(uint16_t actor_or_object_id1, uint16_t actor_or_object_id2);
void vm_draw_object(uint8_t local_object_id, uint8_t x, uint8_t y);
void vm_set_camera_follow_actor(uint8_t actor_id);
void vm_camera_at(uint8_t x);
void vm_set_camera_to(uint8_t x);
void vm_camera_pan_to(uint8_t x);
void vm_print_sentence(void);
void vm_revert_sentence(void);
void vm_verb_new(uint8_t slot, uint8_t verb_id, uint8_t x, uint8_t y, const char* name);
void vm_verb_delete(uint8_t slot);
void vm_verb_set_state(uint8_t slot, uint8_t state);
#ifdef SCUMM_V3
void vm_update_verbs(void);
void vm_verb_save_restore(uint8_t sub, uint8_t a, uint8_t b, uint8_t c);
uint8_t actor_find_v3(int16_t x, int16_t y);
uint8_t vm_get_object_walk_v3(uint16_t id, int16_t *x, int16_t *y, uint8_t *dir);
#endif
char *vm_verb_get_name(uint8_t slot);
#ifndef GAME_MM
void vm_insert_savegames_image(void);
#endif
uint8_t vm_savegame_exists(uint8_t slot);
uint8_t vm_save_game(uint8_t slot);
#ifdef SCUMM_V3
char *v3_text_escape(uint8_t kind, int16_t value, char *dest, char *end);
uint16_t v3_read_var_ext(uint16_t ref);
void vm_save_vars_strings(uint8_t save, uint8_t a, uint8_t b);
#ifdef GAME_INDY3
void v3_save_iq(void);
void v3_show_iq(void);                     /* Indy 3: the "i" key */
#endif
void script_start_args_v3(uint8_t script_id, uint16_t a, uint16_t b, uint16_t c);
#endif
#ifdef SCUMM_V3
#ifdef GAME_LOOM
#define V3_NAME_STR0 8     /* saved game n's name is string n + 8 (ScummVM: slot + firstSlot - 1) */
#else
#define V3_NAME_STR0 9
#endif
#endif
uint8_t vm_load_game(uint8_t slot);
void vm_handle_error_wrong_disk(uint8_t expected_disk);

/// Direct read of variable value (only lower 8 bits of variable are read)
#define VAR_DIRECT8(var) (vm_state.variables_lo[var])
/// Direct read of variable value (full 16 bits of variable are read)
#define VAR_DIRECT(var) (make16(vm_state.variables_lo[var], vm_state.variables_hi[var]))

static inline uint16_t vm_read_var(uint8_t var)
{
#ifndef SCUMM_V3
  if (var >= 14 && var <= 16) { // vars 14-16 are special and do automatic indirection
    var = VAR_DIRECT8(var);
  }
#endif
  return VAR_DIRECT(var);
}

static inline uint8_t vm_read_var8(uint8_t var)
{
#ifndef SCUMM_V3
  if (var >= 14 && var <= 16) { // vars 14-16 are special and do automatic indirection
    var = VAR_DIRECT8(var);
  }
#endif
  return VAR_DIRECT8(var);
}

static inline void vm_write_var(uint8_t var, uint16_t value)
{
  vm_state.variables_lo[var] = LSB(value);
  vm_state.variables_hi[var] = MSB(value);
}

/* the camera's centre: v2 keeps it in characters, v3's scripts see pixels */
#ifdef SCUMM_V3
#define CAMERA_VAR_SET()      vm_write_var(VAR_CAMERA_X, camera_x * 8)
#else
#define CAMERA_VAR_SET()      vm_write_var(VAR_CAMERA_X, camera_x)
#endif
#define LIGHTS_VALUE()        VAR_DIRECT8(VAR_CURRENT_LIGHTS)
#define LIGHTS_SET(v)         vm_write_var(VAR_CURRENT_LIGHTS, (v))

/* Things v2 keeps in variables that v3 keeps (or needs) nowhere: its
 * lights are always on, the sentence line and the cursor state are the
 * scripts' own business. */
#ifdef SCUMM_V3
#define CURSOR_STATE_SAVE()   ((void)0)
#define CURSOR_STATE_SET(v)   ((void)0)
#define MSGLEN_SET(v)         ((void)0)
#define MSGLEN_ADD(n)         ((void)0)
#else
#define CURSOR_STATE_SAVE()   (vm_state.cs_cursor_state = VAR_DIRECT8(VAR_CURSOR_STATE))
#define CURSOR_STATE_SET(v)   vm_write_var(VAR_CURSOR_STATE, (v))
#define MSGLEN_SET(v)         vm_write_var(VAR_MSGLEN, (v))
#define MSGLEN_ADD(n)         vm_write_var(VAR_MSGLEN, VAR_DIRECT8(VAR_MSGLEN) + (n))
#endif




#ifdef SCUMM_V3
/* Text on the picture (script_v3_text.c, bank 1). A print string slot keeps
 * its position, right edge, colour and centring from print to print. */
typedef struct {
  int16_t x, y, right;
  uint8_t color, center;
#ifndef SCUMM_V4
  uint8_t height;                 /* of a line, if not the font's */
#endif
} v3_slot_t;
#define V3_KEEP_LEN 24
#ifdef V3_FONTS                    /* script_v3_font.c */
extern v3_slot_t v3_slot[4];
/* center: 1 centred, 2 overhead, and the charset in its high half. 2 and 3
 * are what the next print to 0 and 1 starts from: a print with no text sets
 * them, one with text changes its own only (ScummVM saveDefault). */
/* Texts from the scripts (tools/coco3/check_limits.py holds the games to these) */
#ifdef SCUMM_V4
#define VERB_NAME_MAX   120     /* a verb's or an answer's, as it is read */
#else
#define VERB_NAME_MAX   80
#endif
#define OBJECT_NAME_MAX 48      /* a new name for an object */
#ifdef GAME_PASS
#define V3_TEXT_MAX 272
#else
#define V3_TEXT_MAX 220
#endif
void v3_text_put(const char *text);
#ifdef GAME_PASS
void v3_text_under(uint8_t x, uint8_t y, uint8_t w, uint8_t h);
#endif
void v3_text_wipe(void);
/* print's settings: a sub-op with its operands, or one of these */
enum { TEXT_BEGIN = 16, TEXT_LASTS, TEXT_SAID };
void v3_text_set(uint8_t slot, uint8_t op, int16_t a, int16_t b);
void v3_text_charset(uint8_t n);
void v3_verb_print(uint8_t slot, uint8_t lit);
uint8_t v3_verb_at(uint16_t px, uint8_t py);
#ifdef SCUMM_V4
void v3_verbs_forget_all(void);
#define v3_verbs_forget(first) v3_verbs_forget_all()
#else
void v3_verbs_forget(uint8_t first);
#endif
void v3_font_line(uint8_t scr, uint8_t x, uint8_t y, const char *s, uint8_t color);
extern uint8_t v3_text_y0, v3_text_y1, v3_text_room;
void gfx_clear_overlays(void);
void gfx_cursor_hide(void);
#else
extern v3_slot_t v3_slot[2];
#endif
char *v3_text_slot(void);
extern uint8_t   v3_screen_top, v3_screen_bottom;
void v3_text_draw(uint8_t screen_block);
void v3_text_keep(void);
char *v3_str(uint8_t id);
char *v3_str_cat(char *dest, char *end, uint8_t id);
uint8_t v3_str_op(uint8_t sub, uint8_t id, uint8_t a, uint8_t b);
void v3_str_name(uint8_t id, const char *text);
uint8_t v3_str_size(uint8_t id);
void v3_draw_box(int16_t x, int16_t y, int16_t x2, int16_t y2, uint8_t color);
void v3_text_init(void);
#endif
