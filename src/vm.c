/* CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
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

#include "vm.h"
#ifdef SCUMM_V3
#include "platform.h"
#endif
#include "new_names.h"
#ifdef HAS_PICVERBS
#include "v3_picverbs.h"
#endif
#include "actor.h"
#include "costume.h"
#include "diskio.h"
#include "error.h"
#include "gfx.h"
#include "input.h"
#include "inventory.h"
#include "irq.h"
#include "map.h"
#include "memory.h"
#include "resource.h"
#include "script.h"
#include "sound_mod.h"
#include "sound_sid.h"
#include "ui_strings.h"
#include "util.h"
#include "walk_box.h"
#ifdef SCUMM_V3
#include "objects_v3.h"
#endif
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct room_header {
  uint16_t chunk_size;
  uint16_t unused1;
  uint16_t bg_width;
  uint16_t bg_height;
  uint16_t unused2;
  uint16_t bg_data_offset;
  uint16_t bg_attr_offset;
  uint16_t bg_mask_flag_offset;
  uint16_t unused3;
  uint16_t unused4;
  uint8_t  num_objects;
#ifdef SCUMM_V3
  uint16_t walk_boxes_offset;
#else
  uint8_t  walk_boxes_offset;
#endif
  uint8_t  num_sounds;
  uint8_t  num_scripts;
  uint16_t exit_script_offset;
  uint16_t entry_script_offset;  
};

#ifndef GAME_MM
uint16_t  bootflags;
#endif


struct vm vm_state;
uint8_t vm_flags;
#ifdef GAME_MM
uint8_t game_paused;
uint8_t proc_res_slot[NUM_SCRIPT_SLOTS];
#else
uint8_t proc_res_slot[NUM_SCRIPT_SLOTS];
#endif
uint8_t lang;
uint8_t restart_key_yes;
#ifdef GAME_MM

volatile uint8_t script_watchdog;
#else
uint8_t game_paused;

volatile uint8_t script_watchdog;
#endif
uint8_t need_fadein;
uint8_t ui_state;
#ifdef SCUMM_V3
int8_t v3_userput;
#endif
uint16_t camera_x;
uint16_t camera_target;
uint8_t camera_state;
uint8_t camera_follow_actor_id;

uint8_t  active_script_slot;
uint16_t message_timer;

uint8_t message_color;
char message_buffer[256];
char *message_ptr;
char *print_message_ptr;
uint8_t print_message_num_chars;

// room and object data
uint8_t  room_res_slot;
#ifdef GAME_MM
uint16_t room_width;
#endif
uint8_t  room_width_chars;
uint8_t  num_objects;
uint8_t  obj_page[MAX_OBJECTS];
uint8_t  obj_offset[MAX_OBJECTS];
uint16_t obj_id[MAX_OBJECTS];
uint8_t  screen_update_needed;
#ifdef V3_PARTIAL
#define SLOW_REDRAW 15                  /* jiffies */
static uint8_t objects_waiting;         /* a script has drawn one */
static uint8_t objects_rest;            /* jiffies until they are drawn again */
/* The room's objects from the first drawn to the last. A room starts with
 * the highest at the back; one that a script draws comes to the front, as it
 * painted over the others (the plateau's bridge over the twisted steps). */
static uint8_t object_order[MAX_OBJECTS];
#ifdef GAME_LOOM
uint8_t gfx_crop_cels;                  /* gfx.h (here: every bank sees it) */
uint16_t gfx_cel_page;
uint8_t canvas_first = 0x2D;            /* BLK_ACTOR_WORK */
#endif
#endif

// sentence queue
struct sentence_stack_t sentence_stack;
char sentence_text[41];
uint8_t prev_sentence_highlighted;
uint8_t prev_verb_highlighted;
uint8_t prev_inventory_highlighted;
uint8_t sentence_length;

uint8_t inventory_pos;
uint8_t last_selected_actor;

uint8_t use_sid_sounds;

#ifdef SCUMM_V3
#include "save_v3.h"                    /* the v3 saves carry the game's name (version 1) */
#if defined(HAS_PICVERBS) || defined(GAME_MONKEY)  /* (the picture verbs' second block moved; a 51st verb) */
#define MM_SAVE_VERSION (SAVE_V3_VERSION + 1)
#else
#define MM_SAVE_VERSION SAVE_V3_VERSION
#endif
#else
#define MM_SAVE_VERSION 1
#endif
#ifdef GAME_MM
static const uint8_t savegame_magic[] = {'M', '6', '5', 'M', 'C', 'M', 'P'};  /* (P: with the pseudo-room map) */
static char savegame_file[] = "MM.SAV.0";
#else
#define SAVEGAME_VERSION 4
static const uint8_t savegame_magic[] = {'M', '6', '5', 'Z', 'A', 'K', 'M'};
static char savegame_file[] = "ZAK.SAV.0";
static uint8_t savegames_image_mounted;
#endif
#define SAVE_BOXES_MARK 0xB5
#define SAVE_REMAP_SIZE 0x100   /* gfx_get_remap: actor_remap[16][16] */
#define SAVE_NAMES_MARK 0xB6
#define SAVE_POOL_MARK  0xB7     /* Monkey Island's (find_name) and Indy 3's; before, 12 of 16 bytes */
#ifndef SCUMM_V3                        /* (v3's is in script_v3_state.c's part) */
/* then the sound that was playing, to start again (none in older saves) */
#define SAVE_SOUND_MARK 0xB7
uint8_t sound_coco_playing(void);       /* sound_coco.c */
void    sound_coco_resume(uint8_t id);
#endif

#ifdef GAME_MONKEY
#define NAMES     ((char *)(0x8000 + V4_NAMES_AT))
#define NAMES_END (NAMES + V4_NAMES_SIZE)

/* Object `id`'s name (0: where they end), its block left mapped at $8000 if
 * there is one */
static char *find_name(uint16_t id)
{
  uint8_t was = (uint8_t)(MAP_MMU(SLOT_DATA0) & 0x3F);
  char *p = NAMES;
  uint16_t is;
  MAP_MMU(SLOT_DATA0) = BLK_V4_NAMES;
  while ((is = *(uint16_t *)p) != id) {
    if (!is) {
      MAP_MMU(SLOT_DATA0) = was;
      return NULL;
    }
    for (p += 2; *p; ++p) { }
    ++p;
  }
  return p + 2;
}

static void names_clear(void)
{
  SAVE_DS_AUTO_RESTORE
  MAP_MMU(SLOT_DATA0) = BLK_V4_NAMES;
  memset(NAMES, 0, V4_NAMES_SIZE);
}
#else
static new_name_t *find_name(uint16_t id)
{
  new_name_t *n;
  for (n = new_names; n < new_names + NEW_NAMES; ++n) {
    if (n->id == id) {
      return n;
    }
  }
  return NULL;
}
#define names_clear() memset(new_names, 0, sizeof new_names)
#endif
#ifndef SCUMM_V3                    /* (v3 and v4 verbs carry their own keys) */
static const uint8_t verb_keys[] = {
  0x71, 0x77, 0x65, 0x72, 0x74, // q w e r t
  0x61, 0x73, 0x64, 0x66, 0x67, // a s d f g
  0x7a, 0x78, 0x63, 0x76, 0x62  // z x c v b
};
#endif
static const uint8_t inventory_keys[] = {
  0x69, 0x6f, // i o (inv ul, ur)
  0x6b, 0x6c, // k l (inv bl, br)
  0x75, 0x6a  // u j (inv scroll up, down)
};

// Private functions
static void reset_game_state(void);
static void set_proc_state(uint8_t slot, uint8_t state);
static void process_dialog(uint8_t jiffies_elapsed);
#ifdef DBG_HUD
extern void dbg_hud_draw(uint8_t room, uint16_t cam, uint16_t frame);
#endif
static void stop_current_actor_talking(void);
static void stop_all_dialog(void);
static uint8_t wait_for_jiffy(void);
extern uint8_t diskio_save_slot;
void gfx_get_remap(uint8_t *dst);
void gfx_set_remap(const uint8_t *src);
#ifndef GAME_MM
void gfx_cursor_refresh(void);
#endif
static void read_objects(void);
static void redraw_screen(void);
static void handle_input(void);
#ifdef SCUMM_V3
static void update_timers_v3(uint8_t delta);
#endif

static uint8_t match_parent_object_state(uint8_t parent, uint8_t expected_state);
static void update_script_timers(uint8_t elapsed_jiffies);
static const char *get_object_name(uint16_t global_object_id);
static uint8_t start_child_script_at_address(uint8_t script_slot, uint8_t res_slot, uint16_t offset);
static void execute_sentence_stack(void);
static void load_room(uint8_t room_no);
static uint8_t clamp_camera_x(uint8_t x);
static void update_actors(void);
static void animate_actors(void);
static void override_cutscene(void);
static void update_sentence_line(void);
static void update_sentence_highlighting(void);
static void add_string_to_sentence(const char *str, uint8_t prepend_space);
static void update_verb_interface(void);
static void update_verb_highlighting(void);
static uint8_t get_verb_slot_by_id(uint8_t verb_id);
#ifndef SCUMM_V3
static void select_verb(uint8_t verb_id);
#endif
static const char *get_preposition_name(uint8_t preposition);
static void update_inventory_interface();
static void update_inventory_highlighting(void);
static uint8_t get_hovered_inventory_slot(void);
static uint8_t inventory_ui_pos_to_x(uint8_t pos);
static uint8_t inventory_ui_pos_to_y(uint8_t pos);
static void inventory_scroll_up(void);
static void inventory_scroll_down(void);
#ifndef SCUMM_V3
static void select_inventory(uint8_t inventory_ui_slot);
#endif
static void show_helpscreen(void);

// Private functions (code_main_private)
static void read_walk_boxes(void);
static void clear_all_other_object_states(uint8_t local_object_id);
static void update_camera(void);
/* vm_asm.asm */
uint8_t vm_timer_next(uint8_t slot, uint8_t elapsed, uint8_t *state, int32_t *timers);
uint8_t vm_find_global_slot(uint8_t id, uint8_t *state, uint8_t *type, uint8_t *ids);
uint8_t vm_same_place(uint8_t i, uint8_t count, const uint8_t *like, uint16_t id);
static uint8_t get_hovered_verb_slot(void);
static void verb_new(uint8_t slot, uint8_t verb_id, uint8_t x, uint8_t y, const char* name);
static void verb_delete(uint8_t slot);
#ifdef SCUMM_V3
static uint8_t verb_left_v3(uint8_t slot);
#endif
static void freeze_non_active_scripts(void);
static void unfreeze_scripts(void);
static void add_string_to_sentence_priv(const char *str, uint8_t prepend_space);
static uint8_t resolve_position(uint16_t object_or_actor_id, uint8_t *x, uint8_t *y, uint8_t *room_id);
static void decrease_message_speed(void);
static void increase_message_speed(void);
static void output_text_rate(uint8_t color);
static uint8_t key_to_verb(uint8_t key_code);
static uint8_t key_to_inventory(uint8_t key_code);

/**
  * @defgroup vm_init VM Init Functions
  * @{
  */

/**
  * @brief Initializes the virtual machine
  * 
  * Initializes the virtual machine by setting all script slots to free.
  *
  * Code section: code_init
  */
void vm_init(void)
{
  names_clear();
  if (!diskio_load_index()) {
    MAP_CS_GFX
    // (the MEGA65 turns its screen on here)
#ifdef GAME_MM
    gfx_print_dialog(0x0e, "Loading 00.lfl (Amiga/EN) failed", 32);
#else
    gfx_print_dialog(0x0e, "Loading 00.lfl (Amiga) failed", 32);
#endif
    fatal_error(ERR_INDEX_LOAD_FAILED);
  }

  // init translated strings according to detected language of the index file
  switch (lang) {
    case LANG_EN:
      init_strings_en();
      break;
#ifndef GAME_PASS
    case LANG_DE:
      init_strings_de();
#endif
#ifndef GAME_MM
      break;
    case LANG_ES:
      init_strings_es();
#endif
      break;
    default:
      fatal_error(ERR_LANG_NOT_SUPPORTED);
  }

  for (active_script_slot = 0; active_script_slot < NUM_SCRIPT_SLOTS; ++active_script_slot)
  {
    vm_state.proc_state[active_script_slot] = PROC_STATE_FREE;
  }

  camera_x = 20;
  camera_state = 0;
  camera_follow_actor_id = 0xff;
#ifdef GAME_MM
  vm_write_var(VAR_ACTOR_TALKING, 0);
  ui_state = 0;
  CURSOR_STATE_SET(3);
#else
  ui_state = 0;
#endif
  vm_state.message_speed = 6;
  prev_verb_highlighted = 0xff;
#ifdef HAS_PICVERBS
  v3_picverb(PV_RESET, 0, 0, 0);
#endif
  prev_inventory_highlighted = 0xff;

  for (uint8_t i = 0; i < MAX_VERBS; ++i) {
    vm_state.verbs.id[i] = 0xff;
  }
#ifndef GAME_MM

  game_paused = 0;
#endif
}

/** @} */ // vm_init

//-----------------------------------------------------------------------------------------------

/**
  * @defgroup vm_public VM Public Functions
  * @{
  */

/**
  * @brief Main loop of the virtual machine
  * 
  * The main loop of the virtual machine. This function will never return and runs an infinite
  * loop processing all game logic. It is waiting for at least one jiffy to pass before
  * processing the next cycle of the active scripts.
  *
  * Graphics update is triggered if at least one script has requested a screen update by setting
  * the screen_update_needed flag.
  *
  * Defining this as task as it will never return, and __task will skip saving registers on the
  * stack when entering the function.
  *
  * Code section: code_main
  */
#ifdef PERF_STATS
void perf_cycle(uint16_t elapsed);
void perf_begin(void);
extern volatile uint8_t perf_vsync_lo, perf_vsync_hi;
#endif
#ifdef GAME_LOOM
static uint8_t fire_jiffies;       /* since the fire's last step */
#endif

__task void vm_mainloop(void)
{
#ifdef PERF_STATS
  uint16_t perf_last_vsync = 0;
  uint8_t perf_started = 0;
#endif
  // (the MEGA65 resets its stack here; vm_mainloop is the CoCo's last call
  // from main, so its stack is already near the top)

  MAP_CS_GFX
  gfx_start();
  UNMAP_CS

#ifdef GAME_MM
  vm_flags |= VM_FLAGS_RESET_RESTART;
#else
  vm_flags = VM_FLAGS_RESET_RESTART | VM_FLAGS_DEBUG_SCRIPTS;
#endif

  while (1) {
    if (vm_flags & VM_FLAGS_RESET_RESTART) {
      vm_flags &= ~VM_FLAGS_RESET_RESTART;
      UNMAP_ALL
      MAP_CS_SOUND
      if (use_sid_sounds) {
        c64_stop_all_sounds();
      }
      else {
        sound_reset();
      }

#ifdef GAME_MM
      MAP_CS_GFX
      gfx_fade_out();
#else
      MAP_CS_GFX2
      gfx2_fade_out();
      MAP_CS_GFX
#endif
      gfx_clear_bg_image();
      gfx_reset_actor_drawing();
      gfx_reset_palettes();
      MAP_CS_DISKIO
      diskio_load_game_objects();
      MAP_CS_MAIN_PRIV
      reset_game_state();
#ifdef SCUMM_V3
      names_clear();
      v3_state_reset();   /* (not in reset_game_state: a load uses that) */
#endif
      UNMAP_CS
      script_schedule_init_script();
      wait_for_jiffy(); // this resets the elapsed jiffies timer
    }
  
    script_watchdog = 0;

#ifdef GAME_MM
    uint8_t elapsed_jiffies = 0;
    uint8_t jiffy_threshold = VAR_DIRECT8(VAR_TIMER_NEXT);
    if (jiffy_threshold < 4) jiffy_threshold = 4;
    do {
      elapsed_jiffies += wait_for_jiffy();
    }
    while (elapsed_jiffies < jiffy_threshold);
#else
    uint8_t elapsed_jiffies;
    uint8_t jiffy_threshold = VAR_DIRECT8(VAR_TIMER_NEXT);
    gfx_cursor_refresh();   // the CoCo's cursor is drawn in software, from here
    uint8_t seen_quarters = jiffy_quarters;
    do {
      elapsed_jiffies = jiffy_quarters >> 2;
      if (jiffy_quarters != seen_quarters) {   // once a frame: it cycles its colour
        seen_quarters = jiffy_quarters;
        gfx_cursor_refresh();
      }
    }
    while (elapsed_jiffies < jiffy_threshold);
    jiffy_quarters = 0;
#ifdef GAME_LOOM
    fire_jiffies = fire_jiffies < 200 ? fire_jiffies + elapsed_jiffies : 200;
#endif
#endif

#ifdef PERF_STATS
    /* Sample physical vertical syncs once per game cycle, including time
     * spent in multiple timer waits and the previous cycle's work. */
    {
      uint8_t hi, lo;
      uint16_t now;
      /* The IRQ can interrupt either byte read: retry if the high byte
       * changed, without masking the sound or video interrupts. */
      do {
        hi = perf_vsync_hi;
        lo = perf_vsync_lo;
      } while (hi != perf_vsync_hi);
      now = ((uint16_t)hi << 8) | lo;
      if (perf_started) {
        perf_cycle((uint16_t)(now - perf_last_vsync));
      }
      else {
        perf_begin();
        perf_started = 1;
      }
      perf_last_vsync = now;
    }
#endif

#ifdef SCUMM_V3
    /* A pass that redraws the room takes about a second: count it, or delays,
     * speech and the music timer run at a quarter speed. (Capped so that a
     * disk load doesn't expire them all.) */
    if (elapsed_jiffies > 90) {
      elapsed_jiffies = 90;
    }
#else
    if (elapsed_jiffies > 15) {
      elapsed_jiffies = 15;
    }
#endif

#ifdef V3_PARTIAL
    /* Scripts that animate the scenery draw objects all the time (Monkey
     * Island's bar has a dozen going), and a redraw can take a second. After
     * one that took long the game goes on for as long without another, or
     * nobody could walk about in there. */
    if (objects_rest == 0xff) {
      objects_rest = elapsed_jiffies > SLOW_REDRAW ? elapsed_jiffies : 0;
    }
    else {
      objects_rest = objects_rest > elapsed_jiffies ? objects_rest - elapsed_jiffies : 0;
    }
#endif

    //VICIV.bordercol = 0x01;

    MAP_CS_DISKIO
    diskio_check_motor_off(elapsed_jiffies);
    
    if (!use_sid_sounds) {
      MAP_CS_SOUND
      sound_stop_finished_slots();
    }
    
    UNMAP_CS

    active_script_slot = 0xff;
#ifdef SCUMM_V3
    for (uint8_t i = 0; i < NUM_SCRIPT_SLOTS; ++i) {   /* a new cycle */
      vm_state.proc_type[i] &= (uint8_t)~PROC_TYPE_DIDEXEC;
    }
    update_timers_v3(elapsed_jiffies);
#elif defined(GAME_ZAK)
    {
      static uint8_t music_jiffies;
      for (music_jiffies += elapsed_jiffies; music_jiffies >= 32; music_jiffies -= 32) {
        vm_write_var(VAR_MUSIC_TIMER, VAR_DIRECT(VAR_MUSIC_TIMER) + 1);
      }
    }
#endif
    handle_input();

    update_script_timers(elapsed_jiffies);

    script_run_cycle();

    if (vm_flags & VM_FLAGS_RESET_LOADED_GAME) {
      wait_for_jiffy(); // this resets the elapsed jiffies timer
      vm_flags &= ~VM_FLAGS_RESET_LOADED_GAME;
      continue; // restart game loop if new game was loaded
    }

    execute_sentence_stack();

    process_dialog(elapsed_jiffies);
    update_actors();
    animate_actors();
    MAP_CS_MAIN_PRIV
    update_camera();
#ifdef WALK2
    if (camera_state & CAMERA_STATE_FOLLOW_ACTOR) {
      update_camera();          /* keep up with the doubled walk */
    }
#endif
    UNMAP_CS

    if (use_sid_sounds) {
      c64_sound_handle_play_triggers();
    }
    else {
      sound_handle_play_triggers();
    }

    if (last_selected_actor != VAR_DIRECT8(VAR_SELECTED_ACTOR)) {
      if (last_selected_actor != 0xff) { // makes sure inventory pos is kept when loading a savegame
        inventory_pos = 0;
      }
      last_selected_actor = VAR_DIRECT8(VAR_SELECTED_ACTOR);
    }
#ifndef GAME_MM

    // Special variable just for the intro timing correction hack
    uint8_t objects_drawn = (num_objects_drawn > 0);
#endif


    uint8_t flashlight_on = LIGHTS_VALUE() == 12;
    //debug_out("Flashlight on: %d", flashlight_on);

#ifdef V3_PARTIAL
    if (objects_waiting && !objects_rest) {
      vm_update_bg();
      vm_update_actors();
    }
    if (screen_update_needed & SCREEN_UPDATE_BG) {
      objects_waiting = 0;
      objects_rest = 0xff;        /* (what it takes is known the next time round) */
    }
#endif
    if (screen_update_needed) {
      //VICIV.bordercol = 0x01;
      MAP_CS_GFX
      if (screen_update_needed & SCREEN_UPDATE_FLASHLIGHT) {
        if (flashlight_on) {
          gfx_enable_flashlight();
        }
        else {
          gfx_disable_flashlight();
        }
        // whenever flashlight is toggled, we need to redraw the screen
        // as the rrb layout will change
        vm_update_bg();
        vm_update_actors();
      }
      if (screen_update_needed & SCREEN_UPDATE_BG) {
#ifndef GAME_MM
        objects_drawn++;
#endif
        redraw_screen();
      }
      if (screen_update_needed & SCREEN_UPDATE_ACTORS) {
#ifndef GAME_MM
        objects_drawn++;
#endif
        actor_sort_and_draw_all();
      }

      //VICIV.bordercol = 0x00;
      /* CoCo play-area updates are prepared off-screen and flipped at
       * vsync. Only text/interface updates also write the shown screen. */
      if (screen_update_needed & (SCREEN_UPDATE_DIALOG | SCREEN_UPDATE_VERBS |
                                  SCREEN_UPDATE_INVENTORY | SCREEN_UPDATE_SENTENCE))
#ifdef GAME_MM
      gfx_wait_vsync();
#else
      irq_wait_vsync();
#endif
      //VICIV.bordercol = 0x03;
      if (screen_update_needed & SCREEN_UPDATE_DIALOG) {
        if (print_message_ptr) {
#ifdef SCUMM_V3
          gfx_overlay_dirty(1, 1);           /* (the speech: script_v3_text.c draws it) */
#else
          gfx_print_dialog(message_color, print_message_ptr, print_message_num_chars);
#endif
        }
        else {
          gfx_clear_dialog();
#ifdef SCUMM_V3
          gfx_overlay_dirty(1, 0);
#endif
        }
      }

      if (screen_update_needed & (SCREEN_UPDATE_BG | SCREEN_UPDATE_ACTORS)) {
#ifndef SCUMM_V3
        if (need_fadein) {
          if (LIGHTS_VALUE() == 11) {
            MAP_CS_GFX2
            gfx2_fade_in();
            MAP_CS_GFX
          }
          need_fadein = 0;
        }
#endif
        gfx_update_main_screen();
      }

      if (screen_update_needed & SCREEN_UPDATE_VERBS) {
#ifndef GAME_MM
        objects_drawn += 60;
#endif
        update_verb_interface();
      }

      if (screen_update_needed & SCREEN_UPDATE_INVENTORY) {
        update_inventory_interface();
      }

      if (screen_update_needed & SCREEN_UPDATE_SENTENCE) {
#ifndef GAME_MM
        objects_drawn++;
#endif
        update_sentence_line();
      }

      UNMAP_CS

      screen_update_needed = 0;
    }
#ifdef DBG_HUD
    {
      static uint16_t dbg_frame;
      dbg_hud_draw(VAR_DIRECT8(VAR_SELECTED_ROOM), camera_x, ++dbg_frame);
    }
#endif

    if (flashlight_on) {
      //VICIV.bordercol = 0x01;
      MAP_CS_GFX2
#ifdef GAME_MM
      gfx_update_flashlight();
#else
      gfx2_update_flashlight();
#endif
      UNMAP_CS
      //VICIV.bordercol = 0x00;
      //gfx_flashlight_irq_update(1);
    }

    update_sentence_highlighting();
    update_verb_highlighting();
#ifndef SCUMM_V4
    update_inventory_highlighting();
#endif

#ifndef GAME_MM
    //dengland Here we are going to try to emulate the A500's terrible time at drawing objects, playing music and 
    //loading all at once...?  The method seems pretty good now, giving good audio cues and visual updates.  This is 
    //for NTSC though.  PAL could be slightly different again...
    uint8_t curRoom = VAR_DIRECT8(VAR_REAL_SELECTED_ROOM);
    uint8_t intro_playing = vm_is_script_running(1);
    if (intro_playing &&
       (curRoom == 49 || curRoom == 51 || curRoom == 55 || curRoom == 56 || curRoom == 58)) {
      if (use_sid_sounds) {
        //debug_out("Checking music timer...");
        uint8_t timer = c64_get_music_timer();

        //It goes nowhere to the Amiga scripts...  But its technically "correct" (although we're doing a degrade
        //not reset on read it would still be compatible as the scripts check for >= 2 on the C64 at least)
        //vm_write_var(VAR_MUSIC_TIMER, timer);

        //This may seem coutner-intuitive but the C64 scripts would wait until timer is 2, delaying the current tick
        //but we can only delay after the fact, into the next cycle...
        objects_drawn += (timer > 1) ? 3 : (timer) ? 15 : 0; 
      }

      if (objects_drawn) {
        //debug_out("most important code in the game... %d", objects_drawn);
        for (uint8_t i = 0; i < objects_drawn; i++) {
          irq_wait_vsync();
        }
        wait_for_jiffy();
      }
    }
#endif
    //VICIV.bordercol = 0x00;
  }
}

#ifndef GAME_MM
#ifdef DEBUG_SCRIPTS
void vm_print_slots(void)
{
  if (!(vm_flags & VM_FLAGS_DEBUG_SCRIPTS)) {
    return;
  }

  for (uint8_t slot = 0; slot < NUM_SCRIPT_SLOTS; ++slot) {
    uint8_t state = vm_get_proc_state(slot);
    if (state == PROC_STATE_FREE) {
      continue;
    }
    uint16_t id = make16(vm_state.proc_script_or_object_id[slot], vm_state.proc_object_id_msb[slot]);
    debug_out2(" %d(%d)", slot, id);
    if (!(vm_state.proc_type[slot] & PROC_TYPE_GLOBAL)) {
      debug_msg2("o");
    }
    if (state == PROC_STATE_FREE) {
      debug_msg2("X");
    }
    else if (state == PROC_STATE_WAITING_FOR_TIMER) {
      debug_msg2("W");
    }
    else if (state == PROC_STATE_RUNNING) {
      debug_msg2("R");
    }
    else {
      debug_out2("?%d", state);
    }
    if (vm_state.proc_state[slot] & PROC_FLAGS_FROZEN) {
      debug_msg2("F");
    }
  }
  debug_out("");
}
#endif
#endif

uint8_t vm_get_proc_state(uint8_t slot)
{
  return vm_state.proc_state[slot] & 0x07;
}

/**
  * @brief Returns the current state of the active process
  * 
  * The returned value is the complete state variable of the currently active process.
  * This includes the state in the lower bits and the additional state flags in the
  * upper bits.
  *
  * @return The current state of the active process
  *
  * Code section: code_main
  */
uint8_t vm_get_active_proc_state_and_flags(void)
{
  return vm_state.proc_state[active_script_slot];
}

void vm_change_ui_flags(uint8_t flags)
{
  if (flags & UI_FLAGS_APPLY_FREEZE) {
    SAVE_CS
    MAP_CS_MAIN_PRIV
    if (flags & UI_FLAGS_ENABLE_FREEZE) {
      freeze_non_active_scripts();
    }
    else {
      unfreeze_scripts();
    }
    RESTORE_CS
  }

  if (flags & UI_FLAGS_APPLY_CURSOR) {
    ui_state = (ui_state & ~UI_FLAGS_ENABLE_CURSOR) | (flags & UI_FLAGS_ENABLE_CURSOR);
  }

  if (flags & UI_FLAGS_APPLY_INTERFACE) {
    ui_state = U8((ui_state & ~(UI_FLAGS_ENABLE_INVENTORY | UI_FLAGS_ENABLE_SENTENCE | UI_FLAGS_ENABLE_VERBS)) |
                (flags & (UI_FLAGS_ENABLE_INVENTORY | UI_FLAGS_ENABLE_SENTENCE | UI_FLAGS_ENABLE_VERBS)));
    screen_update_needed |= SCREEN_UPDATE_SENTENCE | SCREEN_UPDATE_VERBS | SCREEN_UPDATE_INVENTORY;
    MAP_CS_GFX
    if (ui_state & UI_FLAGS_ENABLE_SENTENCE) {
      vm_print_sentence();
    } else {
      gfx_clear_sentence();
    }
    if (!(ui_state & UI_FLAGS_ENABLE_VERBS)) {
      gfx_clear_verbs();
    }
    if (!(ui_state & UI_FLAGS_ENABLE_INVENTORY)) {
      gfx_clear_inventory();
    }
    UNMAP_CS
  }

  //debug_out("UI state enable-cursor: %d", ui_state & UI_FLAGS_ENABLE_CURSOR);
  //debug_out("cursor state: %d", VAR_DIRECT8(VAR_CURSOR_STATE));
}

/**
  * @brief Switches the scene to another room
  * 
  * Switches the scene to another room by deactivating the current room and activating the new
  * room. The new room number is stored in VAR_ROOM_NO. The function will also decode the new
  * background image and redraw the screen, including drawing all objects currently visible.
  *
  * Code section: code_main
  */
uint8_t room_reload;   /* loadRoomWithEgo runs even the current room afresh */

void vm_set_current_room(uint8_t room_no)
{
  if (room_no == VAR_DIRECT8(VAR_SELECTED_ROOM) && !room_reload) {
    return;
  }
  room_reload = 0;
#ifdef V3_FONTS
  v3_text_room = 255;     /* (the same room again, by way of room 0, is a new one) */
#endif

  // save DS
  SAVE_DS_AUTO_RESTORE

  struct room_header * room_hdr = (struct room_header *)RES_MAPPED;

  if (SCRIPT_ENDS_WITH_ROOM(active_script_slot)) {
    script_stop_slot(active_script_slot);
  }

  // exit and free old room
  //debug_out("Deactivating old room %d", VAR_DIRECT8(VAR_SELECTED_ROOM));
  stop_all_dialog();
  vm_revert_sentence();

  MAP_CS_GFX
  gfx_clear_dialog();
#ifdef GAME_MM
  gfx_fade_out();
  UNMAP_CS

  if (VAR_DIRECT(VAR_SELECTED_ROOM) != 0) {
#else
  MAP_CS_GFX2
  gfx2_fade_out();
  MAP_CS_GFX
  gfx_reset_room_palette();
  UNMAP_CS

  if (VAR_DIRECT8(VAR_SELECTED_ROOM) != 0) {
#endif
#ifdef GAME_PASS
    sound_stop((uint8_t)(0xC0 + room_no));   /* (sound_coco.c: the room's own music) */
#endif
    map_ds_resource(room_res_slot);
    room_hdr = (struct room_header *)RES_MAPPED;   // (on the CoCo the room's address depends on its page)
#ifdef SCUMM_V4
    uint16_t exit_script_offset = v4_room_block('E', 'X', -1);
    if (exit_script_offset) exit_script_offset += V4_BLOCK;
#else
    uint16_t exit_script_offset = V3_RESOURCE_WORD(room_hdr->exit_script_offset);
#endif
#ifdef SCUMM_V3
    UNMAP_CS                     /* ScummVM runExitScript: the game's script, the room's, the game's second */
    script_start((uint8_t)VAR_DIRECT8(VAR_EXIT_SCRIPT));
    map_ds_resource(room_res_slot);
#endif
    if (exit_script_offset) {
      UNMAP_CS
      script_execute_room_script(exit_script_offset);
    }
#ifdef SCUMM_V3
    script_start((uint8_t)VAR_DIRECT8(VAR_EXIT_SCRIPT2));
#endif

    // stop all room scripts before deactivating the room
    for (uint8_t i = 0; i < NUM_SCRIPT_SLOTS; ++i) {
#ifdef GAME_MM  /* (the v3 games define it too) */
      if (vm_state.proc_state[i] != PROC_STATE_FREE &&
          SCRIPT_ENDS_WITH_ROOM(i)) {
#else
      if (vm_get_proc_state(i) != PROC_STATE_FREE && script_is_room_object_script(i)) {
#endif
        script_stop_slot(i);
      }
    }

    res_deactivate_slot(room_res_slot);
  }

  vm_write_var(VAR_SELECTED_ROOM, room_no);
#ifndef GAME_MM
  vm_write_var(VAR_REAL_SELECTED_ROOM, room_no & 0x80 ? vm_state.pseudo_room_map[room_no & 0x7f] : room_no);
#endif
#ifndef SCUMM_V3
  vm_write_var(VAR_CAMERA_MIN, 20);
  vm_write_var(VAR_CAMERA_MAX, 0xff);
#endif
  actor_remove_all();
#ifdef SCUMM_V3
  platform_reset_colours();    /* (ScummVM startScene: a room's setPalColor is its own) */
#endif

  if (room_no == 0) {
    MAP_CS_GFX
#ifdef GAME_MM
    room_width = 40;
#endif
    room_width_chars = 120;
    gfx_clear_bg_image();
    num_objects = 0;
  }
  else {
#ifdef GAME_MM
    load_room(room_no);
#else
    load_room(VAR_DIRECT8(VAR_REAL_SELECTED_ROOM));
#endif
#ifdef SCUMM_V3
    /* ScummVM room.cpp: the camera's limits are the room's, in pixels */
    vm_write_var(VAR_CAMERA_MIN, 160);
    vm_write_var(VAR_CAMERA_MAX, (uint16_t)room_width_chars * 8 - 160);
#endif
#ifdef SCUMM_V3
    camera_x = 20;                /* ScummVM startScene: centred on the left */
    camera_state = 0;             /* screen, and no longer following */
#endif
    /* V2 preserves the horizontal camera, constrained by the new room. */
    camera_x = clamp_camera_x(U8(camera_x));
    CAMERA_VAR_SET();
    actor_new_room();
  
    // run entry script
    room_hdr = (struct room_header *)RES_MAPPED;   // (load_room left the room mapped)
#ifdef SCUMM_V4
    uint16_t entry_script_offset = v4_room_block('E', 'N', -1);
    if (entry_script_offset) entry_script_offset += V4_BLOCK;
#else
    uint16_t entry_script_offset = V3_RESOURCE_WORD(room_hdr->entry_script_offset);
#endif
#ifdef SCUMM_V3
    UNMAP_CS                     /* ScummVM runEntryScript, in the same order */
    script_start((uint8_t)VAR_DIRECT8(VAR_ENTRY_SCRIPT));
#endif
    if (entry_script_offset) {
      UNMAP_CS
      script_execute_room_script(entry_script_offset);
    }
#ifdef SCUMM_V3
    script_start((uint8_t)VAR_DIRECT8(VAR_ENTRY_SCRIPT2));
#endif
  }

  /* v3 draws once, from the main loop, as ScummVM does: the scripts may
   * still move the camera (loadRoomWithEgo, setCameraAt), and a picture drawn
   * here would be decoded only to be thrown away. */
#ifndef SCUMM_V3
#ifdef GAME_MM
  redraw_screen();
#endif
  need_fadein = 1;
#endif
  vm_update_bg();
  vm_print_sentence();
  UNMAP_CS
#ifndef SCUMM_V3
  if (room_no != 0) script_start(5);
#endif
}

verb_offset_t vm_get_room_object_script_offset(uint8_t verb, uint8_t local_object_id, uint8_t is_inventory)
{
  SAVE_DS_AUTO_RESTORE

  uint8_t *ptr;

  if (is_inventory) {
    UNMAP_DS
    ptr = NEAR_U8_PTR(vm_state.inv_objects[local_object_id]);
  }
  else {
    map_ds_resource(obj_page[local_object_id]);
    ptr = NEAR_U8_PTR(RES_MAPPED + obj_offset[local_object_id]);
  }
#ifdef SCUMM_V3
  /* v3 and v4 (ScummVM getVerbEntrypoint): from byte 17, a verb and its
   * offset as a word */
  verb_offset_t script_offset = 0;
  ptr += 17;
  while (*ptr != 0) {
    if (*ptr == verb || *ptr == 0xff) {
      script_offset = (verb_offset_t)(ptr[1] | ((uint16_t)ptr[2] << 8));
      break;
    }
    ptr += 3;
  }
#else
  ptr += 15;  
  uint8_t script_offset = 0;

  //debug_out("Searching for verb %x in object %d", verb, local_object_id);

  while (*ptr != 0) {
    //debug_out("Verb %x, offset %x", *ptr, *(ptr + 1));
    if (*ptr == verb || *ptr == 0xff) {
      script_offset = *(ptr + 1);
      break;
    }
    ptr += 2;
  }

#endif

  return script_offset;
}

/**
  * @brief Delays the currently active script
  *
  * Initializes the delay timer for the currently active script. Note that the timer
  * is actually counting up, so the script will provide a negative number of ticks
  * as parameter to this function.
  *
  * The scheduler will suspend execution of the currently active process until the
  * timer becomes zero or positive.
  *
  * The process state of the currently active process is set to PROC_STATE_WAITING_FOR_TIMER
  * when this function returns.
  * 
  * @param timer_value The negative amount of ticks to suspend
  *
  * Code section: code_main
  */
void vm_set_script_wait_timer(int32_t negative_ticks)
{
  vm_state.proc_state[active_script_slot] = PROC_STATE_WAITING_FOR_TIMER;
  vm_state.proc_wait_timer[active_script_slot] = negative_ticks;
}

/**
  * @brief Starts a cutscene
  *
  * Starts a cutscene by saving the current game state and setting the cursor and interface
  * state to the cutscene state. The cutscene state is stored in the cutscene variables.
  *
  * Code section: code_main
  */
void vm_cut_scene_begin(void)
{
#ifdef GAME_MM
  vm_state.cs_room = VAR_DIRECT8(VAR_SELECTED_ROOM);
#endif
  CURSOR_STATE_SAVE();
  vm_state.cs_proc_slot = 0xff;
  vm_state.cs_override_pc = 0;
  vm_state.cs_camera_state = camera_state;
  vm_state.cs_ui_state = ui_state;
  CURSOR_STATE_SET(200);
  vm_change_ui_flags(UI_FLAGS_APPLY_FREEZE | UI_FLAGS_ENABLE_FREEZE |
                     UI_FLAGS_APPLY_CURSOR |
                     UI_FLAGS_APPLY_INTERFACE);
  // make sure current activity is stopped when entering cutscene
  vm_revert_sentence();
  sentence_stack.num_entries = 0;
  script_stop(SCRIPT_ID_SENTENCE);
}

void vm_cut_scene_end(void)
{
  /* V2 restores user state, then follows the selected actor for both games.
   * Restoring MM's previous room/camera mode is a V1-only rule. */
  vm_write_var(VAR_OVERRIDE_HIT, 0);
  vm_state.cs_proc_slot = 0xff;
  vm_state.cs_override_pc = 0;
  CURSOR_STATE_SET(vm_state.cs_cursor_state);
  vm_change_ui_flags(vm_state.cs_ui_state | UI_FLAGS_APPLY_CURSOR | UI_FLAGS_APPLY_FREEZE | UI_FLAGS_APPLY_INTERFACE);
  vm_set_camera_follow_actor(VAR_DIRECT8(VAR_SELECTED_ACTOR));
}

void vm_begin_override(void)
{
  vm_state.cs_proc_slot = active_script_slot;
  vm_state.cs_override_pc = script_get_current_pc();
}

/// V2 player actors use variables 42 through 43 in both games.
uint8_t vm_is_player(uint8_t actor_id)
{
#ifdef SCUMM_V3
  return v3_obj_class(actor_id, 23);      /* old-header player class */
#else
  return actor_id >= VAR_DIRECT8(42) && actor_id <= VAR_DIRECT8(43);
#endif
}

/**
  * @brief Outputs a text message on screen for the specified actor
  * 
  * Outputs dialog on screen for the specified actor. The text message is stored in the 
  * text message buffer and the text timer is set to the number of jiffies needed to display
  * the message. The variable VAR_MESSAGE_GOING is set to 1 while the message is presented on
  * screen. It will be reset back to 0 in the main loop once the message timer expires.
  * 
  * For general text outputs, actor_id 0xff can be used. No talking animation will be triggered
  * in that case.
  *
  * The text message is directly printed on screen without waiting for a redraw event.

  * @param actor_id ID of the actor talking, will be used to select the configured text color
  *                 for the text output on screen.
  *
  * Code section: code_main
  */
void vm_say_line(uint8_t actor_id)
{
  /* ScummVM actorTalk: nothing is said by an actor who is somewhere else,
   * and whatever is being said carries on */
  if (actor_id && actor_id < NUM_ACTORS &&
      actors.room[actor_id] != VAR_DIRECT8(VAR_SELECTED_ROOM)) {
    return;
  }

  // check if there is already a message going on
  if (VAR_DIRECT8(VAR_MESSAGE_GOING)) {
    stop_current_actor_talking();
  }

  vm_write_var(VAR_ACTOR_TALKING, actor_id);
 
  if (actor_id == 0xff) {
    // print-line " " will shut everybody's mouth
    if (message_buffer[0] == ' ' && message_buffer[1] == '\0') {
      stop_all_dialog();
      return;
    }

    message_color = actors.talk_color[0];
  } else {
#ifdef GAME_LOOM
    if (message_buffer[0])              /* (a line to clear the last one) */
#endif
    actor_start_talking(actor_id);
    message_color = actors.talk_color[actor_id];
  }

  print_message_ptr = NULL;
  message_ptr = message_buffer;
  message_timer = 0;
  MSGLEN_SET(0);
}

uint8_t vm_get_first_script_slot_by_script_id(uint8_t script_id)
{
  return vm_find_global_slot(script_id, vm_state.proc_state, vm_state.proc_type,
                             vm_state.proc_script_or_object_id);
}

uint8_t vm_is_script_running(uint8_t script_id)
{
  return vm_get_first_script_slot_by_script_id(script_id) != 0xff;
}

/**
  * @brief Requests that the screen is updated
  *
  * The screen update flag is set to 1, which will trigger a screen update in the main loop.
  * The redraw will happen after all active scripts have finished their current execution cycle.
  *
  * Code section: code_main
  */
void vm_update_bg(void)
{
  screen_update_needed |= SCREEN_UPDATE_BG;
}

void vm_update_flashlight(void)
{
  screen_update_needed |= SCREEN_UPDATE_FLASHLIGHT;
}

void vm_update_dialog(void)
{
  screen_update_needed |= SCREEN_UPDATE_DIALOG;
}

void vm_update_actors(void)
{
  screen_update_needed |= SCREEN_UPDATE_ACTORS;
}

void vm_update_sentence(void)
{
  screen_update_needed |= SCREEN_UPDATE_SENTENCE;
}

void vm_update_verbs(void)
{
  screen_update_needed |= SCREEN_UPDATE_VERBS;
}

void vm_update_inventory(void)
{
  screen_update_needed |= SCREEN_UPDATE_INVENTORY;
}

/**
 * @brief Provides pointer to an object header
 *
 * This function is used to get access to an object's header code.
 * It will first check if the object is part of the inventory and if not will
 * check in the current room.
 *
 * @note This function changes DS to map in the memory containing the object_code, so
 * be aware you have to save DS before calling this function if you still need to
 * restore it again afterwards.
 *
 * @param global_object_id ID of the object to get access to
 * @return Pointer to the object header in the mapped DS or NULL if object is not
 * available at the moment.
 */
struct object_code *vm_get_object_hdr(uint16_t global_object_id)
{
  struct object_code *obj_hdr = inv_get_object_by_id(global_object_id);
  if (obj_hdr == NULL) {
    obj_hdr = vm_get_room_object_hdr(global_object_id);
  }
  return obj_hdr;
}

struct object_code *vm_get_room_object_hdr(uint16_t global_object_id)
{
  uint8_t id = vm_get_local_object_id(global_object_id);
  if (id == 0xff) {
    return NULL;
  }

  map_ds_resource(obj_page[id]);
  return (struct object_code *)NEAR_U8_PTR(RES_MAPPED + obj_offset[id]);
}

/**
  * @brief Returns the object id at the given position
  *
  * Returns the object id of the object at the given position. The function will iterate over
  * all objects and check if the object is currently active and if the object position matches
  * the one provided. If a match is found, the object id is returned.
  *
  * @param x The x position of the object in scene coordinates
  * @param y The y position of the object in scene coordinates
  * @return The object id of the object at the given position
  *
  * Code section: code_main
  */
uint16_t vm_get_object_at(uint8_t x, uint8_t y)
{
  SAVE_DS_AUTO_RESTORE

  uint16_t found_obj_id = 0;
  y >>= 2;


  for (uint8_t i = 0; i < num_objects; ++i) {
    map_ds_resource(obj_page[i]);
    struct object_code * obj_hdr = (struct object_code *)(RES_MAPPED + obj_offset[i]);
    //debug_out("Checking object %d at %d, %d state %d - parent_state %d", OBJ_ID(obj_hdr), obj_hdr->pos_x, obj_hdr->pos_y_and_parent_state & 0x7f, vm_state.global_game_objects[OBJ_ID(obj_hdr)] & OBJ_STATE, obj_hdr->pos_y_and_parent_state & 0x80);
    //debug_out("  obj_state %x", vm_state.global_game_objects[OBJ_ID(obj_hdr)]);
#ifdef SCUMM_V3
    /* the live class (setClass changes it): 32 is untouchable */
    {
      uint16_t hit_id = OBJ_ID(obj_hdr);
      if (v3_obj_class(hit_id, 32)) {
        continue;
      }
      map_ds_resource(obj_page[i]);
    }
#else
    if (vm_state.global_game_objects[OBJ_ID(obj_hdr)] & OBJ_CLASS_UNTOUCHABLE) {
      continue;
    }
#endif
    if (obj_hdr->parent != 0) {
      if (!match_parent_object_state(obj_hdr->parent - 1, obj_hdr->pos_y_and_parent_state & 0x80)) {
        continue;
      }
    }

    uint8_t width  = obj_hdr->width;
    uint8_t height = obj_hdr->height_and_actor_dir >> 3;
    uint8_t obj_x  = obj_hdr->pos_x;
    uint8_t obj_y  = obj_hdr->pos_y_and_parent_state & 0x7f;

    if (x >= obj_x && x < obj_x + width && y >= obj_y && y < obj_y + height)
    {
      found_obj_id = OBJ_ID(obj_hdr);
      break;
    }
  }

  return found_obj_id;
}

uint8_t vm_get_object_position(uint16_t global_object_id, uint8_t *x, uint8_t *y)
{
  SAVE_DS_AUTO_RESTORE

  // check if object is an actor
  if (global_object_id < NUM_ACTORS) {
    // in current room?
    if (actors.local_id[global_object_id] == 0xff) {
      return 0;
    }
    *x = actors.x[global_object_id];
#ifdef SCUMM_V3
    *y = actors.y[global_object_id] - actors.elevation[global_object_id];
#else
    *y = actors.y[global_object_id];
#endif
    return 1;
  }

  // check if object is in current room
  struct object_code *obj_hdr = vm_get_room_object_hdr(global_object_id);
  if (!obj_hdr) {
    return 0;
  }
#ifdef SCUMM_V3
  *x = (uint8_t)(OBJ_WALK_X(obj_hdr) >> 3);
  *y = (uint8_t)(OBJ_WALK_Y(obj_hdr) >> 1);
#else
  *x = obj_hdr->walk_to_x;
  /* V2 stores walk Y in eight-pixel cells, with preposition in the high bits.
   * Actor Y uses two-pixel units. */
  *y = (obj_hdr->walk_to_y_and_preposition & 0x1f) << 2;
#endif
  return 2;
}

void vm_set_object_name(uint16_t global_object_id, const char *name)
{
  SAVE_DS_AUTO_RESTORE

#ifdef GAME_MONKEY
  char *end, *p = find_name(global_object_id);
  uint8_t i = 0;
  if (p) {                              /* the old one goes */
    char *from = p;
    while (*from++) { }
    for (p -= 2; from < NAMES_END; ) *p++ = *from++;
    while (p < NAMES_END) *p++ = 0;
  }
  p = find_name(0);
  end = NAMES_END - 3;                  /* (its 0, and the number that ends them) */
  if (p + 1 > end) return;
  *(uint16_t *)(p - 2) = global_object_id;
  for (; i < NEW_NAME_LEN - 1 && p < end && *name && *name != '@'; ++i) {
    *p++ = *name++;                     /* ('@' is padding) */
  }
  *p = 0;
#else
  new_name_t *n = find_name(global_object_id);
  if (!n) {
    n = find_name(0);                   /* (an unused one) */
  }
  if (n) {
    uint8_t i;
    n->id = global_object_id;
    for (i = 0; i < NEW_NAME_LEN - 1 && name[i] && name[i] != '@'; ++i) {
      n->name[i] = name[i];             /* ('@' is padding) */
    }
    n->name[i] = 0;
  }
#endif
}

char *vm_append_object_name(uint16_t global_object_id, char *str)
{
  SAVE_DS_AUTO_RESTORE

  const char *name_ptr = get_object_name(global_object_id);
  if (name_ptr) {
    char c;
    while ((c = *name_ptr) != 0) {
      if (c != '@') {
        *str = c;
        ++str;
      }
      ++name_ptr;
    }
  }
  return str;
}

uint8_t vm_get_local_object_id(uint16_t global_object_id)
{
  for (uint8_t i = 0; i < num_objects; ++i)
  {
    if (obj_id[i] == global_object_id)
    {
      return i;
    }
  }

  return 0xff;
}

uint8_t vm_get_actor_or_object_room(uint16_t actor_or_object_id)
{
  SAVE_DS_AUTO_RESTORE
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
  uint8_t x, y, room_id;
  resolve_position(actor_or_object_id, &x, &y, &room_id);
  return room_id;
}

#ifdef SCUMM_V3
/* resolve_position's (x, y) in pixels: exact for an actor or a room's object */
static void pixel_position(uint16_t id, uint8_t is_actor, uint8_t x, uint8_t y, int16_t *p)
{
  uint8_t dir;
  if (!is_actor && inv_object_available(id)) {
    /* something carried is where its owner is, even in the room it is from
     * (the prisoner's cake); unless the room has it back (15, ScummVM
     * whereIsObject; Loom's whirlwind) */
    is_actor = vm_state.global_game_objects[id] & 0x0f;
    if (is_actor == 15) is_actor = 0;
    else id = is_actor;
  }
  if (is_actor) {
    p[0] = actors.v3[U8(id)].x;
    p[1] = actors.v3[U8(id)].y;
  }
  else if (!vm_get_object_walk_v3(id, p, p + 1, &dir)) {
    p[0] = (int16_t)x << 3;
    p[1] = (int16_t)y << 1;
  }
}

/* ScummVM getObjX / getObjY: FFFF when the object isn't here */
uint16_t vm_position_v3(uint16_t id, uint8_t want_y)
{
  uint8_t x, y, is_actor = id < NUM_ACTORS;
  int16_t p[2];
  if (!is_actor && !vm_get_object_position(id, &x, &y)) return 0xFFFF;
  pixel_position(id, is_actor, x, y, p);
  return (uint16_t)p[want_y];
}

static uint16_t pixel_gap(int16_t a, int16_t b)
{
  return (uint16_t)(a > b ? a - b : b - a);
}
#endif

proximity_t vm_calc_proximity(uint16_t actor_or_object_id1, uint16_t actor_or_object_id2)
{
  SAVE_DS_AUTO_RESTORE

  uint8_t x1, y1, x2, y2, room_id1, room_id2;
  uint8_t is_actor1 = 0;
  uint8_t is_actor2 = 0;

  // resolve the positions of the objects (or actors if id < number of actors)
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
  is_actor1 = resolve_position(actor_or_object_id1, &x1, &y1, &room_id1);
  is_actor2 = resolve_position(actor_or_object_id2, &x2, &y2, &room_id2);

  // if one of the objects is not found, we set the distance to 0xff (maximum)
  if (room_id1 == 0xff || room_id2 == 0xff) {
    return 0xff;
  }

  // actors/objects in different rooms report maximum distance, as well
  if (room_id1 != room_id2) {
    return 0xff;
  }
#ifndef SCUMM_V3
  /* ScummVM treats two actors together in another nonzero room as colocated.
   * Otherwise positions outside the current room are unavailable. */
  if (room_id1 != VAR_DIRECT8(VAR_SELECTED_ROOM)) {
    if (is_actor1 && is_actor2 && room_id1 != 0) {
      return 0;
    }
    return 0xff;
  }
#endif

#ifdef SCUMM_V3
  /* v3/v4 scripts compare getDist in pixels, some with 2 (Loom: has he
   * reached the tent?), so the coarse positions above won't do. */
  {
    int16_t a[2], b[2];
    pixel_position(actor_or_object_id1, is_actor1, x1, y1, a);
    pixel_position(actor_or_object_id2, is_actor2, x2, y2, b);
    if (is_actor1 && !is_actor2) walkbox_correct_pixels(U8(actor_or_object_id1), b, b + 1);
    b[0] = pixel_gap(a[0], b[0]);
    b[1] = pixel_gap(a[1], b[1]);
    return (proximity_t)(b[0] > b[1] ? b[0] : b[1]);
  }
#else
  if (is_actor1 && !is_actor2) {
    // if object1 is an actor and object2 is an object, we need to correct the walk-to position
    // of the object to be in the closest box (seems walk-to positions are often outside of
    // walk boxes, eg. the doorbell in MM). Use the actor id of #1 in that case, as this is
    // then considering all reachable boxes for that actor. 
    walkbox_correct_position_to_closest_box(U8(actor_or_object_id1), &x2, &y2);
  }

  // calculate the distance between the two objects
  uint8_t dx = x1 >= x2 ? x1 - x2 : x2 - x1;
  uint8_t dy = y1 >= y2 ? y1 - y2 : y2 - y1;

  return max(dx, dy);
#endif
}

void vm_draw_object(uint8_t local_id, uint8_t x, uint8_t y)
{
  SAVE_DS_AUTO_RESTORE
  SAVE_CS_AUTO_RESTORE
  map_ds_resource(obj_page[local_id]);
  struct object_code *obj_hdr = (struct object_code *)NEAR_U8_PTR(RES_MAPPED + obj_offset[local_id]);

  /* V2 uses x=FF to retain both coordinates. Walk-to and object positions
   * are encoded in the same eight-pixel units in the room header. */
  if (x != 0xff) {
    uint8_t old_y = obj_hdr->pos_y_and_parent_state & 0x7f;
#ifdef SCUMM_V3
    /* the walk-to point moves with the object (ScummVM o5_drawObject);
     * it is in pixels here, the position in 8-pixel cells */
    {
      int16_t wx = OBJ_WALK_X(obj_hdr) + (((int16_t)x - (int16_t)obj_hdr->pos_x) << 3);
      int16_t wy = OBJ_WALK_Y(obj_hdr) + (((int16_t)y - (int16_t)old_y) << 3);
      obj_hdr->walk_x_lo = (uint8_t)wx; obj_hdr->walk_x_hi = (uint8_t)(wx >> 8);
      obj_hdr->walk_y_lo = (uint8_t)wy; obj_hdr->walk_y_hi = (uint8_t)(wy >> 8);
    }
#else
    obj_hdr->walk_to_x += x - obj_hdr->pos_x;
    uint8_t walk_y = U8((obj_hdr->walk_to_y_and_preposition & 0x1f) + y - old_y);
    obj_hdr->walk_to_y_and_preposition = (obj_hdr->walk_to_y_and_preposition & 0xe0) | (walk_y & 0x1f);
#endif
    obj_hdr->pos_x = x;
    obj_hdr->pos_y_and_parent_state = (obj_hdr->pos_y_and_parent_state & 0x80) | (y & 0x7f);
  }

#ifdef GAME_PASS
  v3_text_under(obj_hdr->pos_x, (uint8_t)(obj_hdr->pos_y_and_parent_state << 3), obj_hdr->width,
                (uint8_t)(obj_hdr->height_and_actor_dir & 0xF8));
#endif
  MAP_CS_MAIN_PRIV
  clear_all_other_object_states(local_id);
#ifdef SCUMM_V3
  v3_obj_set_byte(obj_id[local_id], V3_OBJ_OWNER_STATE,
      (uint8_t)((v3_obj_byte(obj_id[local_id], V3_OBJ_OWNER_STATE) & 0x0f) | 0x10));
  if (obj_id[local_id] < sizeof(vm_state.global_game_objects)) {
    vm_state.global_game_objects[obj_id[local_id]] |= OBJ_STATE;
  }
#else
  vm_state.global_game_objects[obj_id[local_id]] |= OBJ_STATE;
#endif

  /* Queue one composite redraw: removing the old position/replacement is
   * necessary even if the new object lies entirely outside the viewport. */
#ifdef V3_PARTIAL
  {
    /* to the end, the ones after it down by one */
    uint8_t *o = object_order + num_objects, put = local_id, was;
    do {
      was = *--o;
      *o = put;
      put = was;
    } while (was != local_id);
  }
  objects_waiting = 1;
#else
  vm_update_bg();
  vm_update_actors();
#endif
}

void vm_set_camera_follow_actor(uint8_t actor_id)
{
  //debug_out("set-camera-follow-actor %d", actor_id);
  uint8_t room_of_actor = actors.room[actor_id];
  if (room_of_actor != VAR_DIRECT8(VAR_SELECTED_ROOM)) {
    vm_set_current_room(room_of_actor);
    vm_set_camera_to(actors.x[actor_id]);
  }
  else {
    vm_camera_at(actors.x[actor_id]);
  }

  camera_follow_actor_id = actor_id;
  camera_state           = CAMERA_STATE_FOLLOW_ACTOR;
}

void vm_camera_at(uint8_t x)
{
  if (abs((int16_t)camera_x - (int16_t)x) > 20) {
    vm_set_camera_to(x);
  }
  else {
    vm_camera_pan_to(x);
  }
}

void vm_set_camera_to(uint8_t x)
{
  camera_x = clamp_camera_x(x);
  CAMERA_VAR_SET();
  vm_update_bg();
  vm_update_actors();
  camera_state = 0;
}

void vm_camera_pan_to(uint8_t x)
{
  camera_target          = clamp_camera_x(x);
  camera_follow_actor_id = 0xff;
  camera_state           = CAMERA_STATE_MOVE_TO_TARGET_POS | CAMERA_STATE_MOVING;
}

#ifdef SCUMM_V3
void vm_print_sentence(void)  { }   /* (v3 scripts draw their own sentence line) */
void vm_revert_sentence(void) { }
#else
void vm_print_sentence(void)
{
  SAVE_DS_AUTO_RESTORE

  sentence_length = 0;

  //debug_out("Printing sentence");
  uint8_t verb_slot = get_verb_slot_by_id(VAR_DIRECT8(VAR_SENTENCE_VERB));
  //debug_out("  Verb id %d slot %d", VAR_DIRECT8(VAR_SENTENCE_VERB), verb_slot);
  if (verb_slot != 0xff) {
    UNMAP_DS
    add_string_to_sentence(vm_state.verbs.name[verb_slot], 0);
  }

  uint16_t noun1 = VAR_DIRECT(VAR_SENTENCE_NOUN1);
  if (noun1) {
    const char *noun1_name = get_object_name(noun1);
    if (noun1_name) {
      //debug_out("  Noun1 name: %s", noun1_name);
      add_string_to_sentence(noun1_name, 1);
    }
  }
  
  uint8_t preposition = VAR_DIRECT8(VAR_SENTENCE_PREPOSITION);
  if (preposition) {
    UNMAP_DS
    const char *preposition_name = get_preposition_name(preposition);
    if (preposition_name) {
      //debug_out("  Preposition name: %s", preposition_name);
      add_string_to_sentence(preposition_name, 1);
    }
  }

  uint16_t noun2 = VAR_DIRECT(VAR_SENTENCE_NOUN2);
  if (noun2) {
    const char *noun2_name = get_object_name(noun2);
    if (noun2_name) {
      //debug_out("  Noun2 name: %s", noun2_name);
      add_string_to_sentence(noun2_name, 1);
    }
  }

  uint8_t num_chars = sentence_length;
  while (num_chars < 40) {
    sentence_text[num_chars] = '@';
    ++num_chars;
  }  
  sentence_text[40] = '\0';

  vm_update_sentence();
}

void vm_revert_sentence(void)
{
  //debug_out("revert-sentence");
  vm_write_var(VAR_SENTENCE_VERB, VAR_DIRECT(VAR_DEFAULT_VERB));
  vm_write_var(VAR_SENTENCE_NOUN1, 0);
  vm_write_var(VAR_SENTENCE_NOUN2, 0);
  vm_write_var(VAR_SENTENCE_PREPOSITION, 0);
}
#endif

void vm_verb_new(uint8_t slot, uint8_t verb_id, uint8_t x, uint8_t y, const char* name)
{
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
  verb_new(slot, verb_id, x, y, name);
}

void vm_verb_delete(uint8_t slot)
{
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
  verb_delete(slot);
}

void vm_verb_set_state(uint8_t slot, uint8_t state)
{
  vm_state.verbs.state[slot] = state;
}


#ifdef SCUMM_V3
static uint8_t verb_find_save(uint8_t verb_id, uint8_t saveid)
{
  for (uint8_t i = 0; i < MAX_VERBS; ++i) {
    if (vm_state.verbs.id[i] == verb_id && vm_state.verbs.saveid[i] == saveid) {
      return i;
    }
  }
  return 0xff;
}

/* saveRestoreVerbs, as ScummVM's: save (1) hides the live verbs a..b under
 * the save id c, restore (2) kills the live ones and brings the saved back,
 * delete (3) kills the saved. */
void vm_verb_save_restore(uint8_t sub, uint8_t a, uint8_t b, uint8_t c)
{
  uint8_t slot, live;
#ifdef HAS_PICVERBS
  v3_picverb(PV_SAVERESTORE, sub, (uint16_t)(a | ((uint16_t)b << 8)), c);
#endif
  for (;; ++a) {
    if (sub == 1) {
      slot = verb_find_save(a, 0);
      if (slot != 0xff && c) {
        vm_state.verbs.saveid[slot] = c;
        vm_state.verbs.sstate[slot] = vm_state.verbs.state[slot];
        vm_state.verbs.state[slot] = 0;
      }
    } else {
      slot = verb_find_save(a, c);
      if (slot != 0xff) {
        if (sub == 2) {
          live = verb_find_save(a, 0);
          if (live != 0xff) verb_delete(live);
          vm_state.verbs.saveid[slot] = 0;
          vm_state.verbs.state[slot] = vm_state.verbs.sstate[slot];
        } else if (sub == 3) {
          verb_delete(slot);
        }
      }
    }
    if (a >= b) break;
  }
  vm_update_verbs();
}

#endif

char *vm_verb_get_name(uint8_t slot)
{
  return vm_state.verbs.name[slot];
}

#ifndef GAME_MM
void vm_insert_savegames_image(void)
{
  if (savegames_image_mounted) {
    return;
  }
  SAVE_CS_AUTO_RESTORE
  MAP_CS_DISKIO
  diskio_insert_savegames_image();
  savegames_image_mounted = 1;
}
#endif

uint8_t vm_savegame_exists(uint8_t slot)
{
#ifdef GAME_MM
  savegame_file[7] = slot + 0x30;
  MAP_CS_DISKIO
  uint8_t exists = diskio_file_exists(savegame_file);
  UNMAP_CS
#else
  SAVE_CS_AUTO_RESTORE
  MAP_CS_DISKIO
  savegame_file[8] = slot + 0x30;
  uint8_t exists = diskio_file_exists(savegame_file);
#endif
  return exists;
}

uint8_t vm_save_game(uint8_t slot)
{
#ifdef GAME_MM
  char    filename[11];
  uint8_t version = MM_SAVE_VERSION;
#else
  uint8_t version = SAVEGAME_VERSION;
#endif

  uint8_t   heap_slot;
  uint16_t *locked_resources;
  uint8_t   num_locked_resources;

  SAVE_DS_AUTO_RESTORE
  SAVE_CS_AUTO_RESTORE
  MAP_CS_DISKIO

#ifdef GAME_INDY3
  v3_save_iq();                  // (first: it writes a file of its own)
#endif
  heap_slot            = res_reserve_heap(5);
  map_ds_resource(heap_slot);
  locked_resources     = NEAR_U16_PTR(RES_MAPPED);
  num_locked_resources = res_get_locked_resources(locked_resources, 255);

  uint8_t *pal_ptr = NEAR_U8_PTR(RES_MAPPED + 0x200);
  gfx_get_remap(pal_ptr);        // the CoCo's actor palettes: remap tables

#ifdef GAME_MM
  savegame_file[7] = slot + 0x30;
#else
  savegame_file[8] = slot + 0x30;
#endif
  diskio_save_slot = slot;       // the CoCo writes the slot as the stream comes
  diskio_open_for_writing();
  diskio_write((uint8_t __huge *)savegame_magic, sizeof(savegame_magic));
  diskio_write((uint8_t __huge *)&version, 1);
#ifdef SCUMM_V3
  {                                      /* the name the script put in its string */
    char name[SAVE_NAME_LEN];
    const char *str = v3_str(slot + V3_NAME_STR0);
    uint8_t i;
    for (i = 0; i < SAVE_NAME_LEN; ++i) {    /* (cut, and 0 to the end) */
      name[i] = i < SAVE_NAME_LEN - 1 && str[i] ? str[i] : 0;
    }
    diskio_write((uint8_t __huge *)name, SAVE_NAME_LEN);
  }
#endif

  script_prepare_save();
  vm_state.saved_camera_x      = U8(camera_x);
  vm_state.saved_camera_follow = camera_state == CAMERA_STATE_FOLLOW_ACTOR
                                   ? U8(camera_follow_actor_id | 0x80) : (uint8_t)0;

  // write global vm state
  diskio_write((uint8_t __huge *)&vm_state, sizeof(vm_state));

  // write inventory objects
  UNMAP_DS
  for (uint8_t i = 0; i < MAX_INVENTORY; ++i) {
    struct object_code *object = vm_state.inv_objects[i];
    if (object) {
      diskio_write((uint8_t __huge *)object, OBJ_SIZE(object));
    } 
  }

  // write actors
  diskio_write((uint8_t __huge *)&actors, sizeof(actors));

  // write locked resources states
  diskio_write((uint8_t __huge *)&num_locked_resources, 1);
  map_ds_resource(heap_slot);    // a huge pointer is a heap offset here
  diskio_write((uint8_t __huge *)locked_resources, num_locked_resources * 2);

  // write palettes
  diskio_write((uint8_t __huge *)pal_ptr, SAVE_REMAP_SIZE);
#ifdef HAS_PICVERBS
  v3_picverb(PV_SAVE, 0, 0, 0);
#endif

  {                                /* the walk boxes scripts have locked */
    uint8_t hdr[2];
    hdr[0] = SAVE_BOXES_MARK;
    hdr[1] = num_walk_boxes;
    diskio_write((uint8_t __huge *)hdr, 2);
    for (uint8_t i = 0; i < hdr[1]; ++i) {
      message_buffer[i] = walkbox_get_box_classes(i);
    }
    diskio_write((uint8_t __huge *)message_buffer, hdr[1]);
#ifdef GAME_MONKEY
    hdr[0] = SAVE_POOL_MARK;            /* and the objects' new names */
    diskio_write((uint8_t __huge *)hdr, 1);
    for (uint16_t at = 0; at < V4_NAMES_SIZE; at += 16) {
      MAP_MMU(SLOT_DATA0) = BLK_V4_NAMES;
      memcpy(message_buffer, NAMES + at, 16);
      diskio_write((uint8_t __huge *)message_buffer, 16);
    }
#else
#ifdef GAME_INDY3
#undef  SAVE_NAMES_MARK
#define SAVE_NAMES_MARK SAVE_POOL_MARK
#endif
    hdr[0] = SAVE_NAMES_MARK;           /* and the objects' new names */
    diskio_write((uint8_t __huge *)hdr, 1);
    for (uint16_t at = 0; at < sizeof new_names; at += 16) {
      memcpy(message_buffer, (uint8_t *)new_names + at, 16);
      diskio_write((uint8_t __huge *)message_buffer, 16);   /* (the disk code */
    }                                                 /* can't see the bank) */
#endif
#ifndef SCUMM_V3
    hdr[0] = SAVE_SOUND_MARK;
    hdr[1] = sound_coco_playing();
    diskio_write((uint8_t __huge *)hdr, 2);
#endif
  }
#ifdef SCUMM_V3
  v3_state_save();
#endif

  diskio_close_for_writing(savegame_file, FILE_TYPE_SEQ);

  res_free_heap(heap_slot);

  return 0;
}

uint8_t vm_load_game(uint8_t slot)
{
#ifdef GAME_MM
  char     filename[11];
#endif
  uint8_t  magic_hdr[8];
  uint8_t  num_locked_resources;

#ifdef GAME_MM
  uint16_t     cur_pc           = script_get_current_pc();
#endif
  uint8_t      cur_script_id    = active_script_slot < NUM_SCRIPT_SLOTS   /* (not from F1's menu) */
                                    ? vm_state.proc_script_or_object_id[active_script_slot] : (uint8_t)0;
  uint8_t      heap_slot        = res_reserve_heap(5);
  struct object_code *  heap_obj_huge    = (struct object_code *)res_get_huge_ptr(heap_slot);
  struct object_code *  heap_obj_near    = (struct object_code *)RES_MAPPED;
  uint16_t    *locked_resources = NEAR_U16_PTR(RES_MAPPED);
  uint8_t     *pal_ptr          = NEAR_U8_PTR(RES_MAPPED + 0x200);

  SAVE_CS_AUTO_RESTORE
  MAP_CS_SOUND
  if (use_sid_sounds) {
    c64_stop_all_sounds();
  }
  else {
    sound_reset();
  }

  MAP_CS_DISKIO

#ifdef GAME_MM
  savegame_file[7] = slot + 0x30;
#else
  savegame_file[8] = slot + 0x30;
#endif
  diskio_open_for_reading(savegame_file, FILE_TYPE_SEQ);
  diskio_read(magic_hdr, sizeof(magic_hdr));
  for (uint8_t i = 0; i < 7; ++i) {
    if (magic_hdr[i] != savegame_magic[i]) {
      diskio_close_for_reading();
      return 1;
    }
  }
  // check version
#ifdef GAME_MM
  if (magic_hdr[7] != MM_SAVE_VERSION) {
#else
  if (magic_hdr[7] != SAVEGAME_VERSION) {
#endif
    diskio_close_for_reading();
    return 1;
  }

  if (diskio_verify_save()) {            /* (all of it, while this game is whole) */
    diskio_close_for_reading();
    return 1;
  }

#ifdef SCUMM_V3
  {                                      /* (the name is for the list) */
    uint8_t name[SAVE_NAME_LEN];
    diskio_read(name, SAVE_NAME_LEN);
  }
#endif
  MAP_CS_MAIN_PRIV
  reset_game_state();
  MAP_CS_DISKIO

  // read data from disk
  diskio_read((uint8_t *)&vm_state, sizeof(vm_state));
  script_restore_context();

  // read inventory objects; older saves may have a stale inventory count
  vm_state.inv_num_objects = 0;
  map_ds_resource(heap_slot);
  for (uint8_t i = 0; i < MAX_INVENTORY; ++i) {
    if (!vm_state.inv_objects[i]) {
      continue;
    }
    diskio_read((uint8_t *)heap_obj_near, 2);
    diskio_read(((uint8_t *)heap_obj_near) + 2, OBJ_SIZE(heap_obj_near) - 2);
    // This will overwrite the inventory pointer vm_state.inv_objects[i] as it will
    // allocate new memory for the object via malloc.
    inv_copy_object_data(i, heap_obj_near);   // (the heap slot is mapped)
    ++vm_state.inv_num_objects;
  }

  // read actors
  diskio_read((uint8_t *)&actors, sizeof(actors));

  // read locked resources states
  diskio_read((uint8_t *)&num_locked_resources, 1);
  map_ds_resource(heap_slot);
  diskio_read((uint8_t *)locked_resources, num_locked_resources * 2);

  // read palettes
  diskio_read(pal_ptr, SAVE_REMAP_SIZE);
#ifdef HAS_PICVERBS
  v3_picverb(PV_LOAD, 0, 0, 0);
#endif
#ifdef SCUMM_V3
  gfx_shake(0);
#endif

  uint8_t boxes[2];                /* (zeros past the end of an older save) */
  diskio_read(boxes, 2);
  if (boxes[0] != SAVE_BOXES_MARK) {
    boxes[1] = 0;
  }
  diskio_read((uint8_t *)message_buffer, boxes[1]);
  diskio_read(boxes, 1);
  names_clear();
#ifdef GAME_MONKEY
  {
    char one[16];
    uint16_t at = 0;
    char *to = NAMES;
    if (boxes[0] == SAVE_POOL_MARK) at = V4_NAMES_SIZE;
    if (boxes[0] == SAVE_NAMES_MARK) at = 12 * 16;
    for (; at; at -= 16) {
      diskio_read((uint8_t *)one, 16);
      if (boxes[0] == SAVE_POOL_MARK) {
        MAP_MMU(SLOT_DATA0) = BLK_V4_NAMES;
        memcpy(to, one, 16);
        to += 16;
      }
      else if (*(uint16_t *)one) {
        vm_set_object_name(*(uint16_t *)one, one + 2);
      }
    }
  }
#else
  if (boxes[0] == SAVE_NAMES_MARK) {
    char one[16];
    for (uint16_t at = 0; at < sizeof new_names; at += 16) {
      diskio_read((uint8_t *)one, 16);
      memcpy((uint8_t *)new_names + at, one, 16);
    }
  }
#ifdef GAME_INDY3
  else if (boxes[0] == 0xB6) {
    char one[16];
    for (uint8_t i = 0; i < 12; ++i) {
      diskio_read((uint8_t *)one, 16);
      if (*(uint16_t *)one) vm_set_object_name(*(uint16_t *)one, one + 2);
    }
  }
#endif
#endif
#ifdef SCUMM_V3
  v3_state_load();
#else
  uint8_t playing[2];
  diskio_read(playing, 2);
#endif

  diskio_close_for_reading();

  map_ds_resource(heap_slot);
  gfx_set_remap(pal_ptr);
#ifdef SCUMM_V3
  {   /* A big room needs the whole heap: free the scratch pages first, the
       * list of locks kept after the box classes. */
    uint8_t most = (uint8_t)((255 - boxes[1]) >> 1);
    if (num_locked_resources > most) {
      num_locked_resources = most;
    }
    memcpy(message_buffer + boxes[1], locked_resources, num_locked_resources * 2);
    locked_resources = (uint16_t *)(message_buffer + boxes[1]);
    res_free_heap(heap_slot);
  }
#endif
  load_room(VAR_DIRECT8(VAR_SELECTED_ROOM));
  for (uint8_t i = 0; i < boxes[1] && i < num_walk_boxes; ++i) {
#ifdef SCUMM_V3
    walkbox_set_classes_v3(i, message_buffer[i]);   /* (their own bank) */
#else
    walk_box_classes[i] = message_buffer[i];
#endif
  }
  if (vm_state.saved_camera_x) {
    camera_x = vm_state.saved_camera_x;
    if (vm_state.saved_camera_follow) {
      camera_follow_actor_id = vm_state.saved_camera_follow & 0x7f;
      camera_state           = CAMERA_STATE_FOLLOW_ACTOR;
    }
    CAMERA_VAR_SET();
    vm_update_bg();
    vm_update_actors();
  }
#ifndef SCUMM_V3
  map_ds_resource(heap_slot);
#endif
  for (uint8_t proc_slot = 0; proc_slot < NUM_SCRIPT_SLOTS; ++proc_slot) {
    if ((vm_state.proc_state[proc_slot] & 7) == PROC_STATE_FREE) continue;
    uint8_t type = vm_state.proc_type[proc_slot];
    if (type & PROC_TYPE_INVENTORY) fatal_error(ERR_NOT_IMPLEMENTED);
    if (type & PROC_TYPE_GLOBAL) {
      uint8_t id = vm_state.proc_script_or_object_id[proc_slot];
      if (id == cur_script_id) active_script_slot = proc_slot;
#ifdef SCUMM_V3
      if (type & PROC_TYPE_LOCAL) {
        /* its pc is from the 256-byte page the script starts in */
        proc_res_slot[proc_slot] = room_res_slot + MSB(script_local_offset(id));
        continue;
      }
#endif
      uint8_t page = res_provide(RES_TYPE_SCRIPT, id, 0);
      res_activate_slot(page);
      proc_res_slot[proc_slot] = page;
    }
    else {
      proc_res_slot[proc_slot] = room_res_slot;
    }
  }

  // lock resources
  for (uint8_t i = 0; i < num_locked_resources; ++i, ++locked_resources) {
    uint8_t  type  = MSB(*locked_resources);
    uint8_t  index = LSB(*locked_resources);
    res_provide(type, index, 0);
    res_lock(type, index, 0);
  }
  
#ifdef SCUMM_V3
  v3_state_fixup();             /* (last: the locks were in message_buffer) */
#else
  res_free_heap(heap_slot);
  if (playing[0] == SAVE_SOUND_MARK && playing[1] != 0xff) {
    sound_coco_resume(playing[1]);
  }
#endif

  UNMAP_CS
  script_break();

  vm_flags |= VM_FLAGS_RESET_LOADED_GAME;

  return 0;
}

void vm_handle_error_wrong_disk(uint8_t expected_disk)
{
  SAVE_CS_AUTO_RESTORE
  SAVE_DS_AUTO_RESTORE
  UNMAP_DS

#ifdef GAME_MM
  char error_str[41];
  sprintf(error_str, ui_strings[UI_STR_SWITCH_DISK], expected_disk);
#else
  char error_str[81];
  uint8_t num_chars = U8(sprintf(error_str, ui_strings[UI_STR_SWITCH_DISK], expected_disk));
#endif

  input_key_pressed = 0; // ack the latest key in the queue
  MAP_CS_GFX
  gfx_clear_dialog();
#ifdef GAME_MM
  gfx_print_interface_text(0, 0, error_str, TEXT_STYLE_SENTENCE);
#else
  gfx_print_dialog(TEXT_STYLE_SENTENCE, error_str, num_chars);
#endif
  script_watchdog = WATCHDOG_TIMEOUT;
  wait_for_jiffy();  // this resets the elapsed jiffies timer

  MAP_CS_DISKIO
  while (1) {
    if (input_key_pressed) {
      if (input_key_pressed == 0x0d) {
        wait_for_jiffy();  // this resets the elapsed jiffies timer
        break;
      }
      else {
        // ack all other key presses
        input_key_pressed = 0;
      }
    }
    uint8_t elapsed_jiffies = wait_for_jiffy();
    diskio_check_motor_off(elapsed_jiffies);
  }

  MAP_CS_GFX
  gfx_clear_dialog();
}

/// @} // vm_public

//-----------------------------------------------------------------------------------------------

/**
  * @defgroup vm_private VM Private Functions
  * @{
  */

static void set_proc_state(uint8_t slot, uint8_t state)
{
  vm_state.proc_state[slot] &= ~0x07; // clear state without changing flags
  vm_state.proc_state[slot] |= state;
}

static uint8_t is_room_object_script(uint8_t slot)
{
  return (vm_state.proc_type[slot] & PROC_TYPE_GLOBAL) == 0;
}

/**
  * @brief Processes the dialog timer
  *
  * Decreases the dialog timer by the number of jiffies elapsed since the last call. Clears
  * the dialog area on screen and resets the dialog active variable when the timer reaches
  * zero. Note that the dialog timer is counting down.
  *
  * Parsing handles special control characters:
  * - 0x01: Next line
  * - 0x02: Keep dialog - no dialog timer will elapse, new messages will be appended
  * - 0x03: Break dialog - break dialog into multiple parts, each part to be displayed
  *                        one after another and with its own dialog timer
  * 
  * @param jiffies_elapsed The number of jiffies elapsed since the last call
  *
  * Code section: code_main
  */
static void process_dialog(uint8_t jiffies_elapsed)
{
  if (message_ptr == NULL && message_timer == 0) {
    // no new dialog to process and no recent one to handle
    return;
  }

  // If the message is still to be finalised, return if we already processed it
  if (!VAR_DIRECT8(VAR_MESSAGE_GOING) && print_message_ptr) {
    return;
  }

  if (message_ptr && message_timer == 0) {
    print_message_num_chars = 0;
    uint8_t timer_chars = 0;
    while (1) {
      char c = message_ptr[print_message_num_chars];
      if (c == '\0') {
        break;
      }
      if (c == 0x02 || c == 0x03) {
        break;
      }
      ++print_message_num_chars;
      if (c != 0x01) {
        ++timer_chars;          /* (spaces take their time too, ScummVM) */
      }
    }

    MSGLEN_ADD(print_message_num_chars);

    print_message_ptr = message_ptr;
    vm_update_dialog();

    if (VAR_DIRECT8(VAR_MESSAGE_GOING)) {
      message_ptr += print_message_num_chars;
      if (*message_ptr == '\0') {
        message_ptr = NULL;
      }
      else if (*message_ptr == 0x03) {
        ++message_ptr;
      }
      
      // Message timer is only started if we have a completed message in message_ptr 
      // (VAR_MESSAGE_GOING is set)
#ifdef SCUMM_V3
      /* ScummVM v3: the talk delay is 60 ticks and VAR_CHARINC (variable 37, set
       * by the game and by the speed keys) for every character shown */
      message_timer = 60 + (uint16_t)timer_chars * VAR_DIRECT8(37);
#else
      message_timer = 60 + (uint16_t)timer_chars * (uint16_t)vm_state.message_speed;
#endif
    }
    return;
  }

  if (!message_ptr || *message_ptr != 0x02) {
    if (message_timer >= jiffies_elapsed)
    {
      message_timer -= jiffies_elapsed;
    }
    else
    {
      message_timer = 0;
    }
  }

  if (!message_timer && !message_ptr) {
    stop_current_actor_talking();
  }
}

#ifdef SCUMM_V3
void vm_stop_talking(void)
{
  stop_current_actor_talking();
}

#endif
static void stop_current_actor_talking(void)
{
  uint8_t actor_talking = VAR_DIRECT8(VAR_ACTOR_TALKING);
  if (actor_talking) {
    actor_stop_talking(actor_talking);
  }
  print_message_ptr = NULL;
  vm_update_dialog();
  vm_write_var(VAR_MESSAGE_GOING, 0);
  MSGLEN_SET(0);
  vm_write_var(VAR_ACTOR_TALKING, 0);
}

static void stop_all_dialog(void)
{
  print_message_ptr = NULL;
  message_ptr = NULL;
  message_timer = 0;
  vm_update_dialog();
  // stop talking animation for all actors
  actor_stop_talking(0xff);
  vm_write_var(VAR_MESSAGE_GOING, 0);
  MSGLEN_SET(0);
  vm_write_var(VAR_ACTOR_TALKING, 0);
}

/**
  * @brief Waits for at least one jiffy to have passed since the last call
  *
  * Waits until at least one jiffy has passed since the last call. The function will return
  * the number of jiffies elapsed since the last call. If at least one jiffy has passed
  * already since the last call, the function will return immediately.
  * 
  * @return The number of jiffies elapsed since the last call
  *
  * Code section: code_main
  */
static uint8_t wait_for_jiffy(void)
{
#ifdef GAME_MM
  SAVE_CS_AUTO_RESTORE
  MAP_CS_GFX
  uint8_t num_jiffies_elapsed = gfx_wait_for_jiffy_timer();
#else
  uint8_t num_jiffies_elapsed = irq_wait_for_jiffy_timer();
  jiffy_quarters = 0;
#endif
  return num_jiffies_elapsed;
}

/**
  * @brief Reads object data for the current room
  *
  * Reads all offsets for object images and object data from the current room resource. The
  * function will read the number of objects from the room header and then read the object
  * offsets and image offsets from the room resource. The function will then read the object
  * metadata and image data for each object and store it in the object data arrays.
  *
  * The images are decoded and kept in gfx memory for fast drawing on screen.
  *
  * Needs cs_gfx mapped and the room resource mapped to DS.
  *
  * Code section: code_main
  */
static void read_objects(void)
{
  struct offset {
    uint8_t lsb;
    uint8_t msb;
  };

  uint8_t __huge* room_ptr = res_get_huge_ptr(room_res_slot);

  struct room_header * room_hdr = (struct room_header *)RES_MAPPED;
  num_objects = room_hdr->num_objects;

  uint16_t *image_offset = NEAR_U16_PTR(RES_MAPPED + sizeof(struct room_header));
  struct offset *obj_hdr_offset = (struct offset *)(image_offset + room_hdr->num_objects);

#ifdef SCUMM_V3
  if (num_objects > MAX_OBJECTS) {
    num_objects = MAX_OBJECTS;   /* never write past the object arrays */
  }
#endif
  for (uint8_t i = 0; i < num_objects; ++i)
  {
    // read object and image offsets
    uint8_t cur_obj_offset = obj_hdr_offset->lsb;
    uint8_t cur_obj_page = room_res_slot + obj_hdr_offset->msb;
    uint16_t cur_image_offset = V3_RESOURCE_WORD(*image_offset);
    ++obj_hdr_offset;
    ++image_offset;
    obj_offset[i] = cur_obj_offset;
    obj_page[i] = cur_obj_page;
#ifdef V3_PARTIAL
    object_order[i] = (uint8_t)(num_objects - 1 - i);
#endif

    // read object metadata from header
    map_ds_resource(cur_obj_page);
    struct object_code * obj_hdr = (struct object_code *)NEAR_U8_PTR(RES_MAPPED + cur_obj_offset);
    obj_id[i] = OBJ_ID(obj_hdr);
    //debug_out("obj %u is local %u", obj_id[i], i);

    // read object image
    gfx_set_object_image(room_ptr + cur_image_offset, 
                         obj_hdr->width, 
                         obj_hdr->height_and_actor_dir >> 3);

    // reset ds back to room header
    map_ds_resource(room_res_slot);
  }
}

/**
  * @brief Redraws the screen
  *
  * Redraws the screen by redrawing the background and all objects currently visible on screen.
  * The function will read the object data from the object data arrays and draw the objects
  * on screen at their current position.
  *
  * @note This function will change CS and DS but won't restore them.
  *
  * Code section: code_main
  */
static void redraw_screen(void)
{
  MAP_CS_GFX

#ifdef GAME_MM
  // draw background
  gfx_draw_bg(LIGHTS_VALUE() == 11);
#else
  uint8_t lights_on = LIGHTS_VALUE() == 11;

  if (!lights_on) {
    need_fadein = 0;
  }

  // draw background
  gfx_draw_bg(lights_on);
#endif

  // draw all visible room objects
  uint8_t mapped;             /* (most objects share a page: map it once) */
#ifdef V3_PARTIAL
  do {
  mapped = 0xff;
#endif
#ifdef V3_PARTIAL
  for (uint8_t n = 0; n < num_objects; ++n)
  {
    uint8_t i = object_order[n];
#else
  for (int8_t i = (mapped = 0xff, num_objects - 1); i >= 0; --i)
  {
#endif
    // OBJ_STATE is used to determine visibility of object in this room
    if (!(vm_state.global_game_objects[obj_id[i]] & OBJ_STATE)) {
      continue;
    }
    if (obj_page[i] != mapped) {
      mapped = obj_page[i];
      map_ds_resource(mapped);
    }
    struct object_code * obj_hdr = (struct object_code *)NEAR_U8_PTR(RES_MAPPED + obj_offset[i]);
    if (obj_hdr->parent != 0) {
      if (!match_parent_object_state(obj_hdr->parent - 1, obj_hdr->pos_y_and_parent_state & 0x80)) {
        continue;
      }
    }
    uint8_t x = obj_hdr->pos_x;
    int8_t screen_x = I8(x - camera_x + 20);
    if (screen_x >= 40 || (int16_t)screen_x + (int16_t)obj_hdr->width <= 0) {
      continue;
    }
    int8_t screen_y = obj_hdr->pos_y_and_parent_state & 0x7f;
    UNMAP_DS
    mapped = 0xff;

    gfx_draw_object(i, x, screen_y, screen_x);
  }
#ifdef V3_PARTIAL
  } while (gfx_objects_done());
#endif
#ifndef SCUMM_V3
  gfx_mask_done();
#endif
}

#ifdef SCUMM_V3
/* ScummVM runInputScript: the verb script (variable 32) with the click
 * area (1 verbs and the interface, 2 the scene, 4 a key), a value and a
 * mode. */
static void run_input_script(uint8_t area, uint16_t val, uint8_t mode)
{
  UNMAP_CS
  script_start_args_v3((uint8_t)VAR_DIRECT8(VAR_VERB_SCRIPT), area, val, mode);
}

/* ScummVM scummLoop's timers (in jiffies), and the music timer the music
 * engine would supply: one step per 125 ticks of 236 Hz (Player_V2), about
 * 32 jiffies. It runs whether or not this machine can play the tune, as
 * scripts wait on it (Indy 3's opening). */
extern uint8_t  sound_v3_card;          /* (sound.c) */
extern uint8_t  sound_music_on;         /* (sound_firq.asm) */
extern uint16_t sound_marks;
static void update_timers_v3(uint8_t delta)
{
  uint8_t i;
  vm_write_var(VAR_TIMER, delta);
  vm_write_var(VAR_TIMER_TOTAL, VAR_DIRECT(VAR_TIMER_TOTAL) + delta);
  for (i = VAR_TMR_1; i <= VAR_TMR_3; ++i) {
    vm_write_var(i, VAR_DIRECT(i) + delta);
  }
#ifdef GAME_INDY3
  for (i = 39; i <= 41; ++i) {          /* the PC version's three extra timers */
    vm_write_var(i, VAR_DIRECT(i) + delta);
  }
#endif
  {
    static uint16_t music_jiffies;
#ifndef GAME_INDY3
    /* Loom and Monkey Island time scenes to the tune: on an MT-32 the markers
     * passed in its track, as their own driver counts them. Monkey Island's
     * title has about one in 20 jiffies; the AdLib's counts are the same */
#ifdef GAME_MONKEY
    uint8_t step = sound_v3_card >= 3 ? 20 : 32;
#else
#define step 32
#endif
    if (sound_v3_card == 4 && sound_music_on) {
      vm_write_var(VAR_MUSIC_TIMER, sound_marks);
      music_jiffies = 0;
      return;
    }
#else
#define step 32
#endif
    for (music_jiffies += delta; music_jiffies >= step; music_jiffies -= step) {
      vm_write_var(VAR_MUSIC_TIMER, VAR_DIRECT(VAR_MUSIC_TIMER) + 1);
    }
  }
}

/* ScummVM's parseEvents + checkExecVerbs for v3: the mouse variables, the
 * cutscene key, the verbs' shortcut keys, and the input script for keys and
 * clicks (the scripts do the rest: the sentence line, walking, inventory). */
static void handle_input(void)
{
  uint8_t  key    = input_key_pressed;
  uint8_t  y      = input_cursor_y;
  uint8_t  i;

  vm_write_var(VAR_MOUSE_X, input_cursor_x);
  vm_write_var(VAR_MOUSE_Y, y);
  vm_write_var(VAR_SCENE_CURSOR_X, input_cursor_x + (uint16_t)(camera_x - 20) * 8);
#ifdef SCUMM_V3                  /* the room's band is what screen() set: 0-144 in Loom */
#define IN_SCENE (y >= v3_screen_top && y < v3_screen_bottom)   /* menu: 0-200 */
#define SCENE_TOP v3_screen_top
#else
#define IN_SCENE (y >= 16 && y < 144)
#define SCENE_TOP 16
#endif
  vm_write_var(VAR_SCENE_CURSOR_Y, IN_SCENE ? (uint16_t)(y - SCENE_TOP) : (uint16_t)0xFFFF);

  if (key) {
    input_key_pressed = 0;
    if (key == 0x20) {                       /* pause */
      MAP_CS_GFX
      UNMAP_DS
      gfx_print_interface_text(0, 0, ui_strings[UI_STR_PAUSED], 0x8F);
      sound_mute_sounds(1);
      for (;;) {
        uint8_t k = input_key_pressed;
        script_watchdog = WATCHDOG_TIMEOUT;
        if (k) {
          input_key_pressed = 0;
          if (k == 0x20) break;
        }
      }
      sound_mute_sounds(0);
      gfx_clear_dialog();
      UNMAP_CS
      wait_for_jiffy();                      /* (resets the elapsed jiffies) */
      return;
    }
    if (key == KEY_RESTART) {                /* (the CoCo's CTRL): ask first */
      MAP_CS_GFX
      UNMAP_DS
      gfx_print_interface_text(0, 0, ui_strings[UI_STR_RESTART], 0x8F);
      script_watchdog = WATCHDOG_TIMEOUT;
      for (;;) {
        uint8_t k = input_key_pressed;
        if (k) {
          input_key_pressed = 0;
          if (k == restart_key_yes) {
            vm_flags |= VM_FLAGS_RESET_RESTART;
          }
          break;
        }
      }
      gfx_clear_dialog();
      UNMAP_CS
      wait_for_jiffy();
      return;
    }
#ifdef GAME_MONKEY
    if (key == KEY_SAVE && v4_save_menu()) { /* (the game has no menu script) */
      wait_for_jiffy();
      return;
    }
#endif
#ifdef GAME_PASS
    if (key == '/') {                        /* (the sampler has help of its own) */
#else
    if (key == 0x1f) {                       /* help */
#endif
      show_helpscreen();
      wait_for_jiffy();
      return;
    }
    if (key == VAR_DIRECT8(VAR_OVERRIDE_KEY)) {
      override_cutscene();
    }
#ifdef GAME_INDY3
    if (key == 'i' && VAR_DIRECT8(VAR_SELECTED_ROOM) != 14 &&
        !message_ptr && !message_timer) {
      v3_show_iq();
      return;
    }
#endif
    if (v3_userput <= 0) {
      return;                                /* userPut is off */
    }
    for (i = 1; i < MAX_VERBS; ++i) {        /* a verb's shortcut key */
      if (vm_state.verbs.id[i] != 0xff && !vm_state.verbs.saveid[i] &&
          vm_state.verbs.state[i] == 1 && vm_state.verbs.key[i] == key) {
        run_input_script(1, vm_state.verbs.id[i], 1);
        return;
      }
    }
    /* the scripts see ScummVM's 319 (F5: save/load) for the CoCo's F2 */
#ifdef GAME_PASS
    if (key == 0x1f) {                       /* and 315 (F1: help) for F1 */
      run_input_script(4, 315, 1);
      return;
    }
#endif
    run_input_script(4, key == KEY_SAVE ? (uint16_t)319 : (uint16_t)key, 1);
    return;
  }

#ifdef GAME_LOOM
  /* Loom's double click is two within 40 jiffies of its variable 12, which
   * it sets to 0 at the first. A game cycle can take longer: two clicks seen
   * in cycles one after the other are one, too. */
  {
    static uint8_t clicked;
    if (input_click) {
      if (clicked && VAR_DIRECT(12) >= 40) vm_write_var(12, 39);
      clicked = 1;
    }
    else {
      clicked = 0;
    }
  }
#endif
  if (input_click) {
    --input_click;
    if (v3_userput > 0) {
      i = get_hovered_verb_slot();
      if (i != 0xff) {
        run_input_script(1, vm_state.verbs.id[i], 0);
      }
      else {
#ifdef HAS_PICVERBS
        i = v3_picdraw(PV_AT, 0, INPUT_CURSOR_X2 >> 2, input_cursor_y >> 3);
        if (i) run_input_script(1, i, 0);
        else
#endif
        run_input_script(IN_SCENE ? 2 : 1, 0, 0);
      }
    }
  }
}
#else
static void handle_input(void)
{
  // mouse cursor handling
  static uint8_t last_input_button_pressed = 0;
  uint8_t current_button_pressed = input_button_pressed;
  uint8_t current_key_pressed    = input_key_pressed;

  uint8_t camera_offset = U8(camera_x - 20);

  vm_write_var(VAR_SCENE_CURSOR_X, (INPUT_CURSOR_X2 >> 2) + camera_offset);
  vm_write_var(VAR_SCENE_CURSOR_Y, (input_cursor_y >> 1) - 8);

  // keyboard handling
  if (current_key_pressed) {
    if (current_key_pressed == VAR_DIRECT8(VAR_OVERRIDE_KEY)) {
      override_cutscene();
    }
    else if (current_key_pressed == '.') {
      input_key_pressed = 0;
      if (message_timer) {
        message_timer = 1;      /* skip to the next line of speech */
      }
    }
    else if (current_key_pressed == 0x20) {
      // handle space key, pause
      //static const char pause_str[] = "Game paused, press SPACE to continue.";

      input_key_pressed = 0; // ack the space key
      MAP_CS_GFX
      UNMAP_DS
      gfx_print_interface_text(0, 18, ui_strings[UI_STR_PAUSED], U8(prev_sentence_highlighted ? TEXT_STYLE_HIGHLIGHTED : TEXT_STYLE_SENTENCE));
      script_watchdog = WATCHDOG_TIMEOUT;

      game_paused = 1;
      if (use_sid_sounds) {
        c64_mute_sounds(1);
      }
      else {
        sound_mute_sounds(1);
      }

      while (1) {
        if (input_key_pressed) {
          if (input_key_pressed == 0x20) {
            game_paused = 0;
            
            if (use_sid_sounds) {
              c64_mute_sounds(0);
            }
            else {
              sound_mute_sounds(0);
            }

            wait_for_jiffy();  // this resets the elapsed jiffies timer
            break;
          }
          else {
            // ack all other key presses
            input_key_pressed = 0;
          }
        }
      }
      
      vm_print_sentence();
    }
    else if (current_key_pressed == 0x1f) {
#ifdef GAME_MM
      // handle HELP key
      show_helpscreen();
#else
      if (use_sid_sounds) {
        c64_mute_sounds(1);
      }
      
      // handle HELP key
      show_helpscreen();

      if (use_sid_sounds) {
        c64_mute_sounds(0);
      }

#endif
      wait_for_jiffy(); // this resets the elapsed jiffies timer
    }
    else if (current_key_pressed == 8) {
      // handle restart key, ask user confirmation
      input_key_pressed = 0; // ack the F8 restart key

      uint8_t actor_talking = VAR_DIRECT8(VAR_ACTOR_TALKING);
      if (actor_talking) {
        actor_stop_talking(actor_talking);
      }
      MAP_CS_GFX
      UNMAP_DS
      gfx_print_dialog(2, ui_strings[UI_STR_RESTART], U8(strlen(ui_strings[UI_STR_RESTART])));
      script_watchdog = WATCHDOG_TIMEOUT;
      
      while (1) {
        if (input_key_pressed) {
          if (input_key_pressed == restart_key_yes) {
            vm_flags |= VM_FLAGS_RESET_RESTART;
            break;
          }
          else {
            wait_for_jiffy();  // this resets the elapsed jiffies timer
            break;
          }
        }
      }
      
      gfx_clear_dialog();
    }
    // handle < and > keys, change message speed
    else if (current_key_pressed == 0x3c) {
      MAP_CS_MAIN_PRIV
      decrease_message_speed();
    }
    else if (current_key_pressed == 0x3e) {      
      MAP_CS_MAIN_PRIV
      increase_message_speed();
    }
    else {
      MAP_CS_MAIN_PRIV
      uint8_t idx = key_to_verb(current_key_pressed);
      if (idx != 0xff) {
        UNMAP_CS
        select_verb(vm_state.verbs.id[idx]);
      }
      else if ((idx = key_to_inventory(current_key_pressed)) != 0xff) {
        UNMAP_CS
        select_inventory(idx);
      }
      else {
        UNMAP_CS
        // handle other key presses
        vm_write_var(VAR_INPUT_EVENT, INPUT_EVENT_KEYPRESS);
        vm_write_var(VAR_CURRENT_KEY, current_key_pressed);
        script_start(SCRIPT_ID_INPUT_EVENT);
      }
    }
    UNMAP_CS
    // ack the key press
    input_key_pressed = 0;
    // no further processing of joystick/mouse input as those might have happened as phantom input of key presses
    return;
  }

#ifdef _CMOC_VERSION_
  /* A click shorter than a game cycle: seen here as a new press. */
  if (input_click && !current_key_pressed) {
    --input_click;
    last_input_button_pressed = 0;
    current_button_pressed = INPUT_BUTTON_LEFT;
  }
#endif

  // joystick/mouse button handling is only done if no keyboard activity was detected
  if (current_button_pressed != last_input_button_pressed)
  {
    last_input_button_pressed = current_button_pressed;

    if (current_button_pressed == INPUT_BUTTON_LEFT)
    {
      if (input_cursor_y >= 16 && input_cursor_y < 144) {
        // clicked in gfx scene
        vm_write_var(VAR_INPUT_EVENT, INPUT_EVENT_SCENE_CLICK);
        script_start(SCRIPT_ID_INPUT_EVENT);
        return;
      }
      else if (input_cursor_y >= 18 * 8 && input_cursor_y < 19 * 8) {
        // clicked on sentence line
        if (ui_state & UI_FLAGS_ENABLE_SENTENCE) {
          vm_write_var(VAR_INPUT_EVENT, INPUT_EVENT_SENTENCE_CLICK);
          script_start(SCRIPT_ID_INPUT_EVENT);
          return;
        }
      }
      else if (input_cursor_y >= 19 * 8 && input_cursor_y < 22 * 8) {
        // clicked in verb zone
        if (ui_state & UI_FLAGS_ENABLE_VERBS) {
          MAP_CS_MAIN_PRIV
          uint8_t verb_slot = get_hovered_verb_slot();
          UNMAP_CS
          if (verb_slot != 0xff) {
            select_verb(vm_state.verbs.id[verb_slot]);
          }
          return;
        }
      }
      else if (input_cursor_y >= 22 * 8 && input_cursor_y < 24 * 8) {
        // clicked in inventory zone
        if (ui_state & UI_FLAGS_ENABLE_INVENTORY) {
          select_inventory(get_hovered_inventory_slot());
        }
      }
    }
  }
}

#endif /* !SCUMM_V3 */

static uint8_t match_parent_object_state(uint8_t parent, uint8_t expected_state)
{
  SAVE_DS_AUTO_RESTORE
  map_ds_resource(obj_page[parent]);

  struct object_code * obj_hdr  = (struct object_code *)NEAR_U8_PTR(RES_MAPPED + obj_offset[parent]);
  uint8_t new_parent   = obj_hdr->parent;
#ifndef SCUMM_V3
  uint8_t cur_state    = vm_state.global_game_objects[OBJ_ID(obj_hdr)] & OBJ_STATE;
#endif
  uint8_t parent_state = obj_hdr->pos_y_and_parent_state & 0x80;

  //debug_out("  check parent %d state %d - expected_state %d", OBJ_ID(obj_hdr), cur_state, expected_state);

#ifdef SCUMM_V3
  if (!v3_obj_state_is(obj_hdr, expected_state)) {
    return 0;
  }
#else
  if (cur_state != expected_state) {
    return 0;
  }
#endif
  if (new_parent == 0) {
    //debug_out("  no further parent, match");
    return 1;
  }

  return match_parent_object_state(new_parent - 1, parent_state);
}

static void update_script_timers(uint8_t elapsed_jiffies)
{
  // elapsed_jiffies is already the platform's logical tick count, including
  // PAL compensation. Do not apply a second, game-specific adjustment.
  // vm_asm.asm does the counting; this port stores N = -delay - 1, and
  // ScummVM resumes when delay < 0: with our increasing counter, N >= 0.
  uint8_t slot = 0;
  while ((slot = vm_timer_next(slot, elapsed_jiffies, vm_state.proc_state,
                               vm_state.proc_wait_timer)) != 0xff)
  {
    set_proc_state(slot, PROC_STATE_RUNNING);
    ++slot;
  }
}

static const char *get_object_name(uint16_t global_object_id)
{
  if (global_object_id < NUM_ACTORS) {   // an actor (ScummVM: objIsActor)
    return actors.name[global_object_id];
  }

#ifdef GAME_INDY3
  /* ScummVM: the DOS release has no name for the second tunnel of the
   * catacombs (object 725, room 59): it has the first one's */
  if (global_object_id == 725 && VAR_DIRECT8(VAR_SELECTED_ROOM) == 59) {
    global_object_id = 724;
  }
#endif

  {
#ifdef GAME_MONKEY
    char *n = find_name(global_object_id);
    if (n) {
      return n;
    }
#else
    new_name_t *n = find_name(global_object_id);
    if (n) {
      return n->name;
    }
#endif
  }

  uint8_t owner = vm_state.global_game_objects[global_object_id] & 0x0f;
  
  if (owner == 0x0f) {
    // is room object
    struct object_code *obj_hdr = obj_hdr = vm_get_room_object_hdr(global_object_id);
    if (obj_hdr) {
      uint16_t name_offset = obj_hdr->name_offset;
      return ((const char *)obj_hdr) + name_offset;
    }
  }

  // is inventory object
  uint8_t inv_pos = inv_get_position_by_id(global_object_id);
  if (inv_pos != 0xff) {
    return inv_get_object_name(inv_pos);
  }

  // not found
  return NULL;
}

#ifdef SCUMM_V3
/* ScummVM checkAndRunSentenceScript: when the sentence script (variable 33)
 * is not running, the newest sentence is its arguments. */
static void execute_sentence_stack(void)
{
  uint8_t script = (uint8_t)VAR_DIRECT8(VAR_SENTENCE_SCRIPT);
  uint8_t slot, n = sentence_stack.num_entries;
  for (slot = 0; slot < NUM_SCRIPT_SLOTS; ++slot) {
    if ((vm_state.proc_state[slot] & 7) != PROC_STATE_FREE &&
        vm_state.proc_script_or_object_id[slot] == script &&
        (vm_state.proc_type[slot] & PROC_TYPE_GLOBAL) &&
        !(vm_state.proc_state[slot] & (PROC_FLAGS_FROZEN | PROC_FLAGS_V3_FREEZE_COUNT))) {
      return;
    }
  }
  if (!n || sentence_stack.freeze[n - 1]) {
    return;
  }
  --sentence_stack.num_entries;
  n = sentence_stack.num_entries;
  if (sentence_stack.noun2[n] && sentence_stack.noun1[n] == sentence_stack.noun2[n]) {
    return;
  }
#ifdef GAME_MONKEY
  /* ScummVM monkey1HermanNoteWorkaround (EGA): giving Herman (7) a note
   * (296, 297) that still lies in its room loops the scripts: pick it up */
  if (sentence_stack.verb[n] == 3 && sentence_stack.noun2[n] == 7 &&
      (sentence_stack.noun1[n] == 296 || sentence_stack.noun1[n] == 297) &&
      (vm_state.global_game_objects[sentence_stack.noun1[n]] & 0x0f) == 0x0f) {
    sentence_stack.verb[n] = 11;
    sentence_stack.noun2[n] = 0;
  }
#endif
  active_script_slot = 0xff;
  UNMAP_CS
  script_start_args_v3(script, sentence_stack.verb[n], sentence_stack.noun1[n], sentence_stack.noun2[n]);
}
#else
static void execute_sentence_stack(void)
{
  /* V2 freeze uses a status bit, not a freeze counter: an existing
   * sentence script still owns the queue while frozen. */
  if (sentence_stack.num_entries == 0 || vm_is_script_running(SCRIPT_ID_SENTENCE)
#ifdef SCUMM_V3
      || sentence_stack.freeze[sentence_stack.num_entries - 1]   /* frozen: waits */
#endif
      ) {
    return;
  }

  --sentence_stack.num_entries;
  uint8_t  verb  = sentence_stack.verb[sentence_stack.num_entries];
  uint16_t noun1 = sentence_stack.noun1[sentence_stack.num_entries];
  uint16_t noun2 = sentence_stack.noun2[sentence_stack.num_entries];
  if (noun2 && noun1 == noun2) return;

  vm_write_var(VAR_CURRENT_VERB, verb);
  vm_write_var(VAR_CURRENT_NOUN1, noun1);
  vm_write_var(VAR_CURRENT_NOUN2, noun2);
  
  verb_offset_t script_offset = 0;
  uint8_t local_object_id = vm_get_local_object_id(noun1);
  uint8_t is_inventory;

  if (local_object_id != 0xff) {
    is_inventory = 0;
  }
  else {
    is_inventory = 1;
    local_object_id = inv_get_position_by_id(noun1);
  }

  if (local_object_id != 0xff) {
    script_offset = vm_get_room_object_script_offset(verb, local_object_id, is_inventory);
  }

  vm_write_var(VAR_VALID_VERB, script_offset != 0);

  //debug_out(" verb %d, noun1 %d, noun2 %d, valid_verb %d", verb, noun1, noun2, script_offset != 0);

  script_start(SCRIPT_ID_SENTENCE);
}

#endif /* !SCUMM_V3 */

static void load_room(uint8_t room_no)
{
  struct room_header * room_hdr = (struct room_header *)RES_MAPPED;
#ifndef GAME_MM

  // reset flag indicating that a savegame image was already mounted when loading any room
  savegames_image_mounted = 0;
#endif

#ifdef SCUMM_V3
  /* (GAME_MM is defined too) Monkey Island's forest is 20 rooms, 201 to 220,
   * with one picture, 58: the scripts tell them apart by variable 4 */
  if ((room_no & 0x80) && vm_state.pseudo_room_map[room_no & 0x7f]) {
    room_no = vm_state.pseudo_room_map[room_no & 0x7f];
  }
  VAR_DIRECT8(VAR_REAL_SELECTED_ROOM) = room_no;
#endif
  room_res_slot = res_provide(RES_TYPE_ROOM, room_no, 0);
  res_activate_slot(room_res_slot);
  map_ds_resource(room_res_slot);
  room_hdr = (struct room_header *)RES_MAPPED;   // (on the CoCo the room's address depends on its page)
  uint16_t room_width_px = V3_RESOURCE_WORD(room_hdr->bg_width);
#ifdef GAME_INDY3
  /* ScummVM (bug #6679): the first EGA release says the book of maps (room
   * 64) is 1,793 wide: its 224 strips don't exist */
  if (room_width_px == 1793) {
    room_width_px = 320;
  }
#endif
#ifdef GAME_MM
  room_width = room_width_px;
#endif
  room_width_chars = U8(room_width_px / 8);
  uint16_t bg_data_offset = V3_RESOURCE_WORD(room_hdr->bg_data_offset);
  uint16_t bg_masking_offset = V3_RESOURCE_WORD(room_hdr->bg_attr_offset);

  MAP_CS_GFX
  uint8_t __huge* bg_data = res_get_huge_ptr(room_res_slot) + bg_data_offset;
  gfx_decode_bg_image(bg_data, room_width_px);
  gfx_decode_masking_buffer(bg_masking_offset, room_width_px);

  map_ds_resource(room_res_slot);

  read_objects();
  MAP_CS_MAIN_PRIV
  read_walk_boxes();
}

static uint8_t clamp_camera_x(uint8_t x)
{
#ifdef SCUMM_V3
  /* the limits are the scripts' variables, in pixels (centre of the view) */
  uint8_t max_camera_x = (uint8_t)(VAR_DIRECT(VAR_CAMERA_MAX) >> 3);
  uint8_t min_camera_x = (uint8_t)(VAR_DIRECT(VAR_CAMERA_MIN) >> 3);
  if (max_camera_x > room_width_chars - 20) {
    max_camera_x = room_width_chars - 20;
  }
  if (x > max_camera_x) {
    return max_camera_x;
  }
  return max(x, max(min_camera_x, U8(20)));
#else
  uint8_t max_camera_x = VAR_DIRECT8(VAR_CAMERA_MAX);
  if (max_camera_x == 0xff) {
    max_camera_x = room_width_chars - 20;
  }
  
  if (x > max_camera_x) {
    return max_camera_x;
  }
  else {
    uint8_t min_camera_x = max(VAR_DIRECT8(VAR_CAMERA_MIN), U8(20));
    return max(x, min_camera_x);
  }
  return x;
#endif
}

static void update_actors(void)
{
  uint8_t played_sound = 0;

  for (uint8_t i = 0; i < MAX_LOCAL_ACTORS; ++i)
  {
    uint8_t actor_id = local_actors.global_id[i];
    if (actor_id != 0xff) {
      actor_next_step(i);

      if (!played_sound && local_actors.sound_count[i]) {
        if (use_sid_sounds) {
          c64_start_sound(actors.sound[actor_id], 0);
        }
        else {
          sound_play(actors.sound[actor_id]);
        }

        played_sound = 1;
      } 
      local_actors.sound_count[i] = 0;
    }
  }
}

static void animate_actors(void)
{
  for (uint8_t local_id = 0; local_id < MAX_LOCAL_ACTORS; ++local_id)
  {
    if (local_actors.global_id[local_id] != 0xff) {
#ifdef GAME_LOOM
      /* ScummVM's Loom workaround (script.cpp): script 44 drops the frame
       * delay when the nymph flies to wake Bobbin; the fire (actor 4) keeps
       * its pace. By the clock, as this machine's frames aren't a jiffy. */
      if (local_actors.global_id[local_id] == 4 && !VAR_DIRECT8(VAR_TIMER_NEXT) &&
          vm_is_script_running(44)) {
        if (fire_jiffies < 7) continue;
        fire_jiffies = 0;
      }
      /* ScummVM: Hetchel had two heads now and then, when she talks as she
       * flies to the forge and into its chimney (scripts 88 and 87) */
      {
        uint8_t who = local_actors.global_id[local_id];
        if ((who == 11 || who == 12) && (vm_is_script_running(88) || vm_is_script_running(87))) {
          actor_v3_t *a = &actors.v3[who];
          if (a->walk_frame == 6 && a->stand_frame == 6) {
            a->talk_start = a->talk_stop = 6;
          }
          else if (a->walk_frame == 2 && a->stand_frame == 3 && who == 11) {
            a->talk_start = 4;
            a->talk_stop = 5;
          }
        }
      }
#endif
      actor_update_animation(local_id);
    }
  }
}

static void override_cutscene(void)
{
  if (vm_state.cs_override_pc) {
    vm_state.proc_pc[vm_state.cs_proc_slot] = vm_state.cs_override_pc;
    vm_state.cs_override_pc = 0;
#ifdef SCUMM_V3
    vm_state.proc_state[vm_state.cs_proc_slot] &= U8(~(PROC_FLAGS_FROZEN | PROC_FLAGS_V3_FREEZE_COUNT));
#else
    vm_state.proc_state[vm_state.cs_proc_slot] &= U8(~PROC_FLAGS_FROZEN);
#endif
    if (vm_state.proc_state[vm_state.cs_proc_slot] == PROC_STATE_WAITING_FOR_TIMER) {
      vm_state.proc_state[vm_state.cs_proc_slot] = PROC_STATE_RUNNING;
    }
    vm_write_var(VAR_OVERRIDE_HIT, 1);
  }
#ifndef GAME_MM
  else {
    UNMAP_CS
    // no cutscene was running, provide override key press to input event script
    vm_write_var(VAR_INPUT_EVENT, INPUT_EVENT_KEYPRESS);
    vm_write_var(VAR_CURRENT_KEY, VAR_DIRECT8(VAR_OVERRIDE_KEY));
    script_start(SCRIPT_ID_INPUT_EVENT);
  }
#endif
}

static void update_sentence_line(void)
{
#ifndef GAME_LOOM                       /* (it has none) */
  if (!(ui_state & UI_FLAGS_ENABLE_SENTENCE)) {
    gfx_clear_sentence();
    return;
  }

  gfx_print_interface_text(0, 18, sentence_text, TEXT_STYLE_SENTENCE);

  prev_sentence_highlighted = 0;
#endif
}

static void update_sentence_highlighting(void)
{
#ifndef V3_FONTS                       /* (the sentence is a verb there) */
  if (!(ui_state & UI_FLAGS_ENABLE_CURSOR)) {
    return;
  }

  if (input_cursor_y >= 18 * 8 && input_cursor_y < 19 * 8) {
    if (!prev_sentence_highlighted) {
      MAP_CS_GFX
      gfx_change_interface_text_style(0, 18, 40, TEXT_STYLE_HIGHLIGHTED);
      UNMAP_CS
      prev_sentence_highlighted = 1;
    }
  }
  else {
    if (prev_sentence_highlighted) {
      MAP_CS_GFX
      gfx_change_interface_text_style(0, 18, 40, TEXT_STYLE_SENTENCE);
      UNMAP_CS
      prev_sentence_highlighted = 0;
    }
  }
#endif
}

static void add_string_to_sentence(const char *str, uint8_t prepend_space)
{
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
  add_string_to_sentence_priv(str, prepend_space);
}

static void update_verb_interface(void)
{
#ifdef V3_FONTS
  /* each verb by itself, where it changed (script_v3_font.c) */
  if (ui_state & UI_FLAGS_ENABLE_VERBS) {
    uint8_t i;
    UNMAP_DS
    gfx_clear_overlays();
    for (i = 1; i < MAX_VERBS; ++i) v3_verb_print(i, 0);
    prev_verb_highlighted = 0xff;
  }
  else {
    gfx_clear_verbs();
  }
#else
  gfx_clear_verbs();
  if (ui_state & UI_FLAGS_ENABLE_VERBS) {
    //debug_out("Updating verbs");
    UNMAP_DS
    for (uint8_t i = 0; i < MAX_VERBS; ++i) {
      if (vm_state.verbs.id[i] != 0xff) {
#ifdef SCUMM_V3
        if (vm_state.verbs.state[i] && vm_state.verbs.name[i]) {
          uint8_t color = vm_state.verbs.state[i] == 2 ? vm_state.verbs.dimcolor[i] : vm_state.verbs.color[i];
#ifdef SCUMM_V4
          /* object names ($FF 6 variable) are read now */
          char text[80];
          const char *s = vm_state.verbs.name[i];
          char *d = text;
          while (*s && d < text + 40) {
            if ((uint8_t)*s == 0xff && s[1] == 6) {
              d = vm_append_object_name(vm_read_var((uint8_t)s[2]), d);
              s += 3;
            }
            else {
              *d++ = *s++;
            }
          }
          *d = 0;
          vm_state.verbs.len[i] = (uint8_t)(d - text);
          gfx_print_interface_text(verb_left_v3(i), vm_state.verbs.y[i], text, 0x80 | color);
#else
          gfx_print_interface_text(verb_left_v3(i), vm_state.verbs.y[i], vm_state.verbs.name[i], 0x80 | color);
#endif
        }
#else
        if (vm_state.verbs.state[i] != 1) {
          uint8_t style = vm_state.verbs.state[i] == 2 ? TEXT_STYLE_DIM : TEXT_STYLE_NORMAL;
          gfx_print_interface_text(vm_state.verbs.x[i], vm_state.verbs.y[i], vm_state.verbs.name[i], style);
        }
#endif
      }
    }
    prev_verb_highlighted = 0xff;
  }
#endif   /* V3_FONTS */
#ifdef HAS_PICVERBS
  v3_picdraw(PV_DRAW, 0, (ui_state & UI_FLAGS_ENABLE_VERBS) != 0, 0);
#endif
}

#ifdef SCUMM_V3
static uint8_t verb_left_v3(uint8_t slot)
{
  uint8_t x = vm_state.verbs.x[slot];
  uint8_t half = vm_state.verbs.len[slot] >> 1;
  return vm_state.verbs.center[slot] ? (x > half ? x - half : (uint8_t)0) : x;
}
#endif

static void update_verb_highlighting(void)
{
  if (!(ui_state & UI_FLAGS_ENABLE_VERBS)) {
    return;
  }

  uint8_t cur_verb = 0xff;
#ifdef SCUMM_V3
  if (input_cursor_y < 200) {
#else
  if (input_cursor_y >= 19 * 8 && input_cursor_y < 22 * 8) {
#endif
    MAP_CS_MAIN_PRIV
    cur_verb = get_hovered_verb_slot();
  }

  if (cur_verb != prev_verb_highlighted) {
    MAP_CS_GFX
#ifdef V3_FONTS
    UNMAP_DS
    if (prev_verb_highlighted != 0xff) v3_verb_print(prev_verb_highlighted, 0);
    if (cur_verb != 0xff) v3_verb_print(cur_verb, 1);
#else
    if (prev_verb_highlighted != 0xff) {
#ifdef SCUMM_V3
      gfx_change_interface_text_style(verb_left_v3(prev_verb_highlighted),
                                      vm_state.verbs.y[prev_verb_highlighted],
                                      vm_state.verbs.len[prev_verb_highlighted],
                                      0x80 | vm_state.verbs.color[prev_verb_highlighted]);
#else
      gfx_change_interface_text_style(vm_state.verbs.x[prev_verb_highlighted], 
                                      vm_state.verbs.y[prev_verb_highlighted], 
                                      vm_state.verbs.len[prev_verb_highlighted], 
                                      TEXT_STYLE_NORMAL);
#endif
    }
    if (cur_verb != 0xff) {
#ifdef SCUMM_V3
      gfx_change_interface_text_style(verb_left_v3(cur_verb), vm_state.verbs.y[cur_verb],
                                      vm_state.verbs.len[cur_verb],
                                      0x80 | vm_state.verbs.hicolor[cur_verb]);
#else
      gfx_change_interface_text_style(vm_state.verbs.x[cur_verb], 
                                      vm_state.verbs.y[cur_verb], 
                                      vm_state.verbs.len[cur_verb], 
                                      TEXT_STYLE_HIGHLIGHTED);
#endif
    }
#endif   /* V3_FONTS */
    prev_verb_highlighted = cur_verb;
  }

  UNMAP_CS
}

static uint8_t get_verb_slot_by_id(uint8_t verb_id)
{
  for (uint8_t i = 0; i < MAX_VERBS; ++i) {
    if (vm_state.verbs.id[i] == verb_id
#ifdef SCUMM_V3
        && !vm_state.verbs.saveid[i]
#endif
        ) {
      return i;
    }
  }
  return 0xff;
}

#ifndef SCUMM_V3
static void select_verb(uint8_t verb_id)
{
  if (verb_id == 0xff) {
    return;
  }
  vm_write_var(VAR_INPUT_EVENT, INPUT_EVENT_VERB_SELECT);
  vm_write_var(VAR_SELECTED_VERB, verb_id);
  script_start(SCRIPT_ID_INPUT_EVENT);
}

#endif

static const char *get_preposition_name(uint8_t preposition)
{
  if (preposition == 0) {
    return NULL;
  }
  return ui_strings[UI_STR_PREP_IN + preposition - 1];
}

static void update_inventory_interface()
{
#ifndef SCUMM_V3
  /* (v4's and Indy 3's inventory is verbs that its script draws; Loom has none, and its
   * staff's notes are where it would be) */
  UNMAP_DS

  struct inventory_display entries;

  gfx_clear_inventory();

  if (ui_state & UI_FLAGS_ENABLE_INVENTORY) {
    inv_update_displayed_inventory();

    char buf[19];
    buf[18] = '\0';
    for (uint8_t ui_pos = 0; ui_pos < inv_ui_entries.num_entries; ++ui_pos) {
      const char *name = get_object_name(
          inv_get_global_object_id(inv_ui_entries.displayed_ids[ui_pos]));
      for (uint8_t j = 0; j < 18; ++j) {
        buf[j] = name[j];
        if (buf[j] == '\0') {
          break;
        }
      }
      gfx_print_interface_text(inventory_ui_pos_to_x(ui_pos), 
                               inventory_ui_pos_to_y(ui_pos), 
                               buf, 
                               TEXT_STYLE_INVENTORY);
    }
    
    if (inv_ui_entries.prev_id != 0xff) {
      gfx_print_interface_text(19, 22, "\xfc\xfd", TEXT_STYLE_INVENTORY_ARROW);
    }

    if (inv_ui_entries.next_id != 0xff) {
      gfx_print_interface_text(19, 23, "\xfe\xff", TEXT_STYLE_INVENTORY_ARROW);
    }
    prev_inventory_highlighted = 0xff;
  }
#endif
}

#ifndef SCUMM_V4
static void update_inventory_highlighting(void)
{
#ifndef V3_FONTS                       /* (the inventory is verbs there) */
  if (!(ui_state & UI_FLAGS_ENABLE_INVENTORY)) {
    return;
  }

  uint8_t cur_inventory = get_hovered_inventory_slot();

  if (cur_inventory != prev_inventory_highlighted) {
    MAP_CS_GFX
    if (prev_inventory_highlighted != 0xff) {
      uint8_t style = (prev_inventory_highlighted & 4) ? TEXT_STYLE_INVENTORY_ARROW : TEXT_STYLE_INVENTORY;
      gfx_change_interface_text_style(inventory_ui_pos_to_x(prev_inventory_highlighted), 
                                      inventory_ui_pos_to_y(prev_inventory_highlighted), 
                                      prev_inventory_highlighted & 4 ? 4 : 18, 
                                      style);
    }
    if (cur_inventory != 0xff) {
      gfx_change_interface_text_style(inventory_ui_pos_to_x(cur_inventory), 
                                      inventory_ui_pos_to_y(cur_inventory), 
                                      cur_inventory & 4 ? 4 : 18, 
                                      TEXT_STYLE_HIGHLIGHTED);
    }
    UNMAP_CS
    prev_inventory_highlighted = cur_inventory;
  }
#endif
}

/**
  * @brief Returns the inventory slot currently hovered by the cursor
  *
  * @return The inventory slot currently hovered by the cursor
  *
  * The following return codes are possible:
  * - 0xff: Cursor is not hovering over any inventory slot
  * - 0-3: Cursor is hovering over an inventory slot
  *   - 0: Top-left slot
  *   - 1: Top-right slot
  *   - 2: Bottom-left slot
  *   - 3: Bottom-right slot 
  * - 4: Cursor is hovering over the scroll-up button
  * - 5: Cursor is hovering over the scroll-down button
  *
  * Code section: code_main
  */
static uint8_t get_hovered_inventory_slot(void)
{
  uint8_t cur_inventory = 0xff;
  
  if (input_cursor_y >= 22 * 8 && input_cursor_y < 24 * 8) {
    if (INPUT_CURSOR_X2 >= 22 * 4) {
      cur_inventory = 1;
    }
    else if (INPUT_CURSOR_X2 < 18 * 4) {
      cur_inventory = 0;
    }
    else {
      cur_inventory = 4;
    }
    if (cur_inventory != 0xff && input_cursor_y >= 23 * 8) {
      cur_inventory += cur_inventory < 4 ? 2 : 1;
    }
  }

  return cur_inventory;
}

static uint8_t inventory_ui_pos_to_x(uint8_t pos)
{
  if (pos & 4) {
    // arrow buttons
    return 18;
  }
  // even slots are on the left, odd slots are on the right
  return (pos & 1) ? 22 : 0;
}

static uint8_t inventory_ui_pos_to_y(uint8_t pos)
{
  if (pos & 4) {
    // arrow buttons
    return 22 + (pos & 1);
  }
  // top slots are at 22, bottom slots are at 23
  return 22 + (pos >> 1);
}

#endif

static void inventory_scroll_up(void)
{
  if (inv_ui_entries.prev_id != 0xff) {
    inventory_pos -= 2;
    vm_update_inventory();
    prev_inventory_highlighted = 0xff;
  }
}

static void inventory_scroll_down(void)
{
  if (inv_ui_entries.next_id != 0xff) {
    inventory_pos += 2;
    vm_update_inventory();
    prev_inventory_highlighted = 0xff;
  }
}

#ifndef SCUMM_V3
static void select_inventory(uint8_t inventory_ui_slot)
{
  if (inventory_ui_slot < 4 && 
      inventory_ui_slot < inv_ui_entries.num_entries) {
    uint8_t inventory_item_id = inv_ui_entries.displayed_ids[inventory_ui_slot];
    if (inventory_item_id < MAX_INVENTORY && vm_state.inv_objects[inventory_item_id]) {
      vm_write_var(VAR_INPUT_EVENT, INPUT_EVENT_INVENTORY_CLICK);
      vm_write_var(VAR_CLICKED_NOUN, inv_get_global_object_id(inventory_item_id));
      script_start(SCRIPT_ID_INPUT_EVENT);
      return;
    }
  }
  else if (inventory_ui_slot == 4) {
    inventory_scroll_up();
    return;
  }
  else if (inventory_ui_slot == 5) {
    inventory_scroll_down();
    return;
  }
}

#endif

static void show_helpscreen(void)
{
#ifdef GAME_MM
  MAP_CS_GFX
  gfx_fade_out();
#else
  MAP_CS_GFX2
  gfx2_fade_out();
  MAP_CS_GFX
#endif
  gfx_clear_dialog();
  gfx_clear_sentence();
  gfx_clear_verbs();
  gfx_clear_inventory();

  // map 0xFF82000 to 0x2000 (CS)
  __disable_interrupts();
  MAP_CS_GFX_HELPSCREEN
  gfx_helpscreen();
  UNMAP_CS_GFX_HELPSCREEN
  __enable_interrupts();

  vm_update_actors();
  vm_update_bg();
  vm_update_dialog();
  vm_update_sentence();
  vm_update_verbs();
  vm_update_inventory();
}

/// @} // vm_private

static void reset_game_state(void)
{
#ifdef HAS_PICVERBS
  v3_picverb(PV_RESET, 0, 0, 0);
#endif
  for (uint8_t i = 0; i < NUM_SCRIPT_SLOTS; ++i) {
    vm_state.proc_state[i]               = PROC_STATE_FREE;
    vm_state.proc_script_or_object_id[i] = 0xff;
#ifdef GAME_MM
    vm_state.proc_parent[i]              = 0xff;
    vm_state.proc_wait_timer[i]          = 0;
  }
#else
    vm_state.proc_wait_timer[i]          = 0;
  }

  memset(vm_state.pseudo_room_map, 0, sizeof(vm_state.pseudo_room_map));
#endif

  UNMAP_DS
  for (uint8_t i = 0; i < MAX_VERBS; ++i) {
    vm_state.verbs.id[i] = 0xff;
    free(vm_state.verbs.name[i]);
  }
  memset(&vm_state.verbs.name, 0, sizeof(vm_state.verbs.name));
  for (uint8_t i = 0; i < MAX_INVENTORY; ++i) {
    INV_FREE(vm_state.inv_objects[i]);
  }
  memset(&vm_state.inv_objects, 0, sizeof(vm_state.inv_objects));
  res_deactivate_and_unlock_all();

  uint8_t var_idx = 0;
  do {
    vm_write_var(var_idx, 0);
  }
  while (++var_idx != 0);
#ifdef GAME_MONKEY
  var_idx = (uint8_t)(MAP_MMU(SLOT_DATA0) & 0x3F);
  MAP_MMU(SLOT_DATA0) = BLK_V4_VARS;
  memset((void *)(0x8000 + V4_VARS_AT), 0, (V4_NUM_VARS - 256) * 2);
  MAP_MMU(SLOT_DATA0) = var_idx;
#endif

  vm_state.num_actor_palettes = 1;
  memset(&actors, 0, sizeof(actors));
  for (uint8_t i = 0; i < NUM_ACTORS; ++i) {
    actors.local_id[i] = 0xff;
#ifdef SCUMM_V3
    actor_defaults_v3(i);      /* scale 255, speeds and animation frames */
    actors.dir[i] = FACING_FRONT;   /* ScummVM initActor(-1): 180 */
#endif
#ifdef GAME_MM
    actors.palette_idx[i] = 1; // default actor palette is index 1
#endif
    if (i < MAX_LOCAL_ACTORS) {
      local_actors.global_id[i] = 0xff;
    }
  }

  vm_state.inv_num_objects   = 0;
#ifdef SCUMM_V3
  vm_state.flashlight_width  = 7;         /* (ScummVM resetScumm) */
  vm_state.flashlight_height = 7;
#else
  vm_state.flashlight_width  = 6;
  vm_state.flashlight_height = 4;
#endif

  active_script_slot         = 0xff;
  camera_x                   = 20;
  camera_state               = 0;
  camera_follow_actor_id     = 0xff;
#ifdef GAME_MM
  vm_write_var(VAR_ACTOR_TALKING, 0);
#endif
  // this ensures that inventory_pos won't get reset to 0
  // (which should not happen when loading a savegame)
  last_selected_actor        = 0xff;
  vm_state.message_speed     = 6;
  message_timer              = 0;
  message_ptr                = NULL;
  print_message_ptr          = NULL;
  prev_verb_highlighted      = 0xff;
  prev_inventory_highlighted = 0xff;

  ui_state = UI_FLAGS_ENABLE_CURSOR | UI_FLAGS_ENABLE_INVENTORY | UI_FLAGS_ENABLE_SENTENCE | UI_FLAGS_ENABLE_VERBS;
#ifdef GAME_MM
  CURSOR_STATE_SET(3);
#endif
#ifdef SCUMM_V3
  {
    /* ScummVM resetScummVars (EGA): the sound card the scripts see
     * (VAR_SOUNDCARD, 48: 0 PC speaker, 1 PCjr/Tandy, 3 AdLib, 4 Roland),
     * from the hardware sound_init found (Loom's scripts then ask for its
     * Roland set); video mode 13, the lights on, the actor count, text speed;
     * Loom also has its sound count and heap space */
    extern uint8_t sound_v3_card;   /* (sound.c works it out) */
    vm_write_var(48, sound_v3_card);
    vm_write_var(49, 13);
    vm_write_var(VAR_CURRENT_LIGHTS, 11);
    vm_write_var(VAR_NUMBER_OF_ACTORS, 13);
    vm_write_var(37, 4);     /* VAR_CHARINC: jiffies per character */
#ifdef GAME_LOOM
    vm_write_var(39, 80);
    vm_write_var(40, 1400);
#endif
  }
#endif
}



static void read_walk_boxes(void)
{
  struct room_header * room_hdr = (struct room_header *)RES_MAPPED;
#ifdef SCUMM_V4
  walkbox_load_v3(0, 0, V3_RESOURCE_WORD(room_hdr->chunk_size));   /* (finds its blocks) */
#elif defined(SCUMM_V3)
  walkbox_load_v3(V3_RESOURCE_WORD(room_hdr->walk_boxes_offset),
                  V3_RESOURCE_WORD(room_hdr->bg_data_offset),
                  V3_RESOURCE_WORD(room_hdr->chunk_size));
#else
  uint8_t *box_ptr = NEAR_U8_PTR(RES_MAPPED + room_hdr->walk_boxes_offset);
  num_walk_boxes = *box_ptr++;
  walk_boxes = (struct walk_box *)box_ptr;
  //debug_out("Reading %d walk boxes", num_walk_boxes);
  for (uint8_t i = 0; i < num_walk_boxes; ++i) {
    struct walk_box * box = (struct walk_box *)box_ptr;
    //debug_out("Walk box %d:", i);
    //debug_out("  uy:  %d", box->top_y);
    //debug_out("  ly:  %d", box->bottom_y);
    //debug_out("  ulx: %d", box->topleft_x);
    //debug_out("  urx: %d", box->topright_x);
    //debug_out("  llx: %d", box->bottomleft_x);
    //debug_out("  lrx: %d", box->bottomright_x);
    //debug_out("  mask: %x", box->mask);
    //debug_out("  classes: %x", box->classes);

    walk_box_classes[i] = box->classes;

    box_ptr += sizeof(struct walk_box);
  }
  walk_box_matrix = box_ptr;
#endif
  /*
  for (uint8_t i = 0; i < num_walk_boxes; ++i) {
    debug_out("  row offset %d = %d", i, *box_ptr++);
  }
  for (uint8_t src_box = 0; src_box < num_walk_boxes; ++src_box) {
    for (uint8_t dst_box = 0; dst_box < num_walk_boxes; ++dst_box) {
      uint8_t next_box = *box_ptr++;
      debug_out("  box matrix[%d][%d] = %d", src_box, dst_box, next_box);
    }
  }*/
}

/**
  * @brief Clears state of objects matching position and size
  *
  * Clears the state of all objects that match the given position and size. The function will
  * iterate over all objects and check if the object is currently active and if the object
  * position and size matches the one provided. If a match is found, the object state is
  * cleared.
  * 
  * @param local_object_id Object in current room to compare with
  */
static void clear_all_other_object_states(uint8_t local_object_id)
{
  SAVE_DS_AUTO_RESTORE

  map_ds_resource(obj_page[local_object_id]);
  struct object_code * obj_hdr = (struct object_code *)(RES_MAPPED + obj_offset[local_object_id]);
  uint8_t width = obj_hdr->width;
  uint8_t height = obj_hdr->height_and_actor_dir >> 3;
  uint8_t x = obj_hdr->pos_x;
  uint8_t y = obj_hdr->pos_y_and_parent_state & 0x7f;
  uint16_t global_object_id = OBJ_ID(obj_hdr);
  uint8_t like[4];
  like[0] = x; like[1] = y; like[2] = width; like[3] = height;

  for (uint8_t i = 0;
       (i = vm_same_place(i, num_objects, like, global_object_id)) != 0xff; ++i)
  {
    struct object_code * obj_hdr = (struct object_code *)(RES_MAPPED + obj_offset[i]);
    {
#ifdef SCUMM_V3
      uint16_t id = OBJ_ID(obj_hdr);
      v3_obj_set_byte(id, V3_OBJ_OWNER_STATE,
          (uint8_t)(v3_obj_byte(id, V3_OBJ_OWNER_STATE) & 0x0f));
      if (id < sizeof(vm_state.global_game_objects)) {
        vm_state.global_game_objects[id] &= U8(~OBJ_STATE);
      }
#else
      vm_state.global_game_objects[OBJ_ID(obj_hdr)] &= U8(~OBJ_STATE);
#endif
#ifndef V3_PARTIAL                       /* (vm_draw_object sees to it) */
      // since actors could potentially be affected, we need to redraw those as well
      vm_update_actors();
#endif
      //debug_out("Cleared state of object %d due to identical position and size", OBJ_ID(obj_hdr));
    }
  }
}

static void update_camera(void)
{
  if (camera_state == CAMERA_STATE_FOLLOW_ACTOR && camera_follow_actor_id == 0xff)
  {
    camera_state = 0;
    return;
  }

  uint16_t old_camera_x = camera_x;
  uint16_t max_camera_x = 0xff;
  uint16_t min_camera_x = 0;
  max_camera_x = clamp_camera_x(U8(max_camera_x));
  min_camera_x = clamp_camera_x(U8(min_camera_x));

  if (camera_state & CAMERA_STATE_FOLLOW_ACTOR)
  {
    camera_target = actors.x[camera_follow_actor_id];
    //debug_out("Camera following actor %d at x %d, cur camera: %d", camera_follow_actor_id, camera_target, camera_x);
  }
  else if (camera_state & CAMERA_STATE_MOVE_TO_TARGET_POS)
  {
    //debug_out("Camera moving to target %d", camera_target);
  }
  else
  {
    return;
  }

#ifdef SCUMM_V3
  if (VAR_DIRECT8(26)) {      /* VAR_CAMERA_FAST_X: jump (moveCamera) */
    if (camera_state & CAMERA_STATE_FOLLOW_ACTOR) {
      int16_t off = (int16_t)camera_target - (int16_t)camera_x;
      if (off > 15) {
        camera_x = clamp_camera_x((uint8_t)(camera_target + 10));
      }
      else if (off < -15) {
        camera_x = (uint8_t)camera_target;
        camera_x = clamp_camera_x(camera_x > 10 ? (uint8_t)(camera_x - 10) : (uint8_t)0);
      }
      camera_state &= (uint8_t)~CAMERA_STATE_MOVING;
    }
    else {
      camera_x = clamp_camera_x((uint8_t)camera_target);
      camera_state = 0;
    }
  }
  else
#endif
  if (camera_state & CAMERA_STATE_MOVING) {
    if (camera_target > camera_x || camera_x < min_camera_x) {
      //debug_msg("Camera continue moving right");
      if (camera_x < max_camera_x) {
        camera_x += 1;
      }
      else {
        camera_state &= ~CAMERA_STATE_MOVING;
        return;
      }
    }
    else if (camera_target < camera_x || camera_x > max_camera_x) {
      //debug_msg("Camera continue moving left");
      if (camera_x > min_camera_x) {
        camera_x -= 1;
      }
      else {
        camera_state &= ~CAMERA_STATE_MOVING;
        return;
      }
    }
    else {
      //debug_msg("Camera reached target");
      camera_state &= ~CAMERA_STATE_MOVING;
      if (camera_state & CAMERA_STATE_MOVE_TO_TARGET_POS) {
        camera_state &= ~CAMERA_STATE_MOVE_TO_TARGET_POS;
      }
      return;
    }
  }
  else {
    if ((camera_target < camera_x - 10 && camera_x > min_camera_x) || camera_x > max_camera_x) {
      //debug_msg("Camera start moving left");
      --camera_x;
      camera_state |= CAMERA_STATE_MOVING;
    }
    else if ((camera_target > camera_x + 10 && camera_x < max_camera_x) || camera_x < min_camera_x) {
      //debug_msg("Camera start moving right");
      ++camera_x;
      camera_state |= CAMERA_STATE_MOVING;
    }
    else {
      return;
    }
  }

  if (camera_x != old_camera_x) {
    CAMERA_VAR_SET();
    //debug_out("camera_x: %d", camera_x);
    vm_update_bg();
    vm_update_actors();
  }
}

static uint8_t get_hovered_verb_slot(void)
{
  uint8_t row = input_cursor_y >> 3;
#ifdef SCUMM_V3
  uint8_t col = INPUT_CURSOR_X2 >> 2;
  uint8_t i;
#ifdef V3_FONTS
  if (row < 2 || row >= 18) {
    i = v3_verb_at(input_cursor_x, input_cursor_y);
    return i != 0xff && vm_state.verbs.state[i] == 1 ? i : 0xff;
  }
#endif
  for (i = 1; i < MAX_VERBS; ++i) {
    if (vm_state.verbs.id[i] != 0xff && vm_state.verbs.state[i] == 1) {
      uint8_t x = verb_left_v3(i);
      if (row == vm_state.verbs.y[i] && col >= x && (uint16_t)col < (uint16_t)x + vm_state.verbs.len[i]) {
        return i;
      }
    }
  }
  return 0xff;
#else
#ifdef GAME_MM
  for (uint8_t i = 0; i < MAX_VERBS; ++i) {
    uint8_t col = INPUT_CURSOR_X2 >> 2;
    if (vm_state.verbs.id[i] != 0xff && vm_state.verbs.state[i] == 0) {
      if (row == vm_state.verbs.y[i] && col >= vm_state.verbs.x[i] && col < vm_state.verbs.x[i] + vm_state.verbs.len[i]) {
#else
  uint8_t col = INPUT_CURSOR_X2 >> 2;
  for (uint8_t i = 0; i < MAX_VERBS; ++i) {
    if (vm_state.verbs.id[i] != 0xff && vm_state.verbs.state[i] == 0) {
      uint8_t verb_x = vm_state.verbs.x[i];
      uint8_t verb_x_end = verb_x + vm_state.verbs.len[i];
      if (row == vm_state.verbs.y[i] && col >= verb_x && col < verb_x_end) {
#endif
        return i;
      }
    }
  }
  return 0xff;
#endif
}

/**
  * @brief Creates a new verb in the verb table
  *
  * Creates a new verb in the verb table at the specified slot. The verb will have the given
  * verb id, position and name. The verb will be added to the verb table and the verb interface
  * will be updated.
  *
  * @param slot The slot in the verb table to create the verb in
  * @param verb_id The verb id of the verb
  * @param x The x position of the verb
  * @param y The y position of the verb
  * @param name The name of the verb
  *
  * Code section: code_main_private
  */
static void verb_new(uint8_t slot, uint8_t verb_id, uint8_t x, uint8_t y, const char* name)
{
  SAVE_DS_AUTO_RESTORE
  UNMAP_DS

#if !defined(GAME_MM) || defined(SCUMM_V3)
  if (vm_state.verbs.id[slot] != 0xff) {
    verb_delete(slot);
  }
#endif
  vm_state.verbs.id[slot] = verb_id;
#ifndef SCUMM_V3
  /* Zero is the V2 enabled state, including in existing saves. */
  vm_state.verbs.state[slot] = 0;
#endif
#ifdef SCUMM_V3
  vm_state.verbs.saveid[slot] = 0;
#endif
  vm_state.verbs.x[slot]  = x;
  vm_state.verbs.y[slot]  = y;

  uint8_t len = U8(strlen(name));
  vm_state.verbs.len[slot] = len;
  ++len; // include null terminator
#if defined(GAME_MM) && !defined(SCUMM_V3)
  vm_state.verbs.name[slot] = (char *)malloc(len);
  strcpy(vm_state.verbs.name[slot], name);
#else
  char *heap_ptr = (char *)malloc(len);
  if (!heap_ptr) {
    fatal_error(ERR_OUT_OF_HEAP_MEMORY);
  }
  strcpy(heap_ptr, name);
  vm_state.verbs.name[slot] = heap_ptr;
#endif

  vm_update_verbs();
}

/**
  * @brief Deletes a verb from the verb table
  *
  * Deletes the verb at the specified slot from the verb table. The verb will be removed from
  * the verb table and the verb interface will be updated.
  *
  * @param slot The slot in the verb table to delete the verb from
  *
  * Code section: code_main_private
  */
static void verb_delete(uint8_t slot)
{
  SAVE_DS_AUTO_RESTORE

  vm_state.verbs.id[slot] = 0xff;
#ifdef SCUMM_V3
  vm_state.verbs.saveid[slot] = 0;
#endif
  UNMAP_DS
  free(vm_state.verbs.name[slot]);
  vm_state.verbs.name[slot] = NULL;

  vm_update_verbs();
}

static void freeze_non_active_scripts(void)
{
  for (uint8_t slot = 0; slot < NUM_SCRIPT_SLOTS; ++slot) {
    if (slot != active_script_slot &&
        (vm_state.proc_state[slot] & 7) != PROC_STATE_FREE &&
        !(vm_state.proc_type[slot] & PROC_TYPE_BACKGROUND)
#ifdef SCUMM_V3
        && !(vm_state.proc_type[slot] & PROC_TYPE_FREEZE_RESISTANT)
#endif
        ) {
      vm_state.proc_state[slot] |= PROC_FLAGS_FROZEN;
    }
  }
}

static void unfreeze_scripts(void)
{
  for (uint8_t slot = 0; slot < NUM_SCRIPT_SLOTS; ++slot) {
    vm_state.proc_state[slot] &= U8(~PROC_FLAGS_FROZEN);
  }
}

static void add_string_to_sentence_priv(const char *str, uint8_t prepend_space)
{
  if (!str) {
    return;
  }

  if (prepend_space && sentence_length < 40) {
    sentence_text[sentence_length++] = ' ';
  }
  while (*str != '\0' && sentence_length < 40) {
    if (*str == '@') {
      ++str;
      continue;
    }
    sentence_text[sentence_length++] = *str++;
  }
}

static uint8_t resolve_position(uint16_t object_or_actor_id, uint8_t *x, uint8_t *y, uint8_t *room_id)
{
  uint8_t is_actor = 0;
  uint8_t actor_id = 0xff;
  if (object_or_actor_id < VM_ACTOR_COUNT) {
    // is an actor
    is_actor = 1;
    actor_id = U8(object_or_actor_id);
  }
  else {
    // is an object
    if (inv_object_available(object_or_actor_id)) {
      // is inventory, return position of owner actor if in current room, but report as object
      is_actor = 0;
      actor_id = vm_state.global_game_objects[object_or_actor_id] & 0x0f;
    }
  }

  // if it is an actor or an inventory object owned by an actor, return (owner) actor position and room
  if (actor_id != 0xff) {
    *x       = actors.x[actor_id];
    *y       = actors.y[actor_id];
    *room_id = actors.room[actor_id];
    return is_actor;
  }

  // is room object
  struct object_code *obj_hdr = vm_get_room_object_hdr(object_or_actor_id);
  if (!obj_hdr) {
    *room_id = 0xff;
  } 
  else {
#ifdef SCUMM_V3
    *x       = (uint8_t)(OBJ_WALK_X(obj_hdr) >> 3);
    *y       = (uint8_t)(OBJ_WALK_Y(obj_hdr) >> 1);
#else
    *x       = obj_hdr->walk_to_x;
    *y       = (obj_hdr->walk_to_y_and_preposition & 0x1f) << 2;
#endif
    *room_id = VAR_DIRECT8(VAR_SELECTED_ROOM);
  }
  return 0;
}

static void decrease_message_speed(void)
{
  if (vm_state.message_speed < 9) {
    ++vm_state.message_speed;
  }
  output_text_rate(0x0a);
}

static void increase_message_speed(void)
{
  if (vm_state.message_speed > 0) {
    --vm_state.message_speed;
  }
  output_text_rate(0x0f);
}

static void output_text_rate(uint8_t color)
{
  uint8_t color_save = actors.talk_color[0];
  actors.talk_color[0] = color;
  sprintf(message_buffer, "TextRate %u", 9 - vm_state.message_speed);
  vm_say_line(0xff);
  vm_write_var(VAR_MESSAGE_GOING, 1);
  actors.talk_color[0] = color_save;
}

static uint8_t key_to_verb(uint8_t key_code)
{
#ifdef SCUMM_V3
  uint8_t i;
  if ((ui_state & UI_FLAGS_ENABLE_VERBS) && key_code) {
    for (i = 1; i < MAX_VERBS; ++i) {
      if (vm_state.verbs.id[i] != 0xff && vm_state.verbs.state[i] == 1 &&
          vm_state.verbs.key[i] == key_code) return i;
    }
  }
  return 0xff;
#else
  if (ui_state & UI_FLAGS_ENABLE_VERBS) {
    for (uint8_t i = 0; i < sizeof(verb_keys); ++i) {
      if (verb_keys[i] == key_code) {
        return i;
      }
    }
  }
  return 0xff;
#endif
}

static uint8_t key_to_inventory(uint8_t key_code)
{
  if (ui_state & UI_FLAGS_ENABLE_INVENTORY) {
    for (uint8_t i = 0; i < sizeof(inventory_keys); ++i) {
      if (inventory_keys[i] == key_code) {
        return i;
      }
    }
  }
  return 0xff;
}

//-----------------------------------------------------------------------------------------------



