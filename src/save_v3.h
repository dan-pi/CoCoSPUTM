/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* what the v3 saved games and script_v3_save.c share with vm.c
 * (the file layout: the 7-byte magic, a version byte, the name the script
 * gave the game in 16 bytes, then the VM's state). */
#ifndef SAVE_V3_H
#define SAVE_V3_H

#define SAVE_V3_MAGIC   {'M', '6', '5', 'M', 'C', 'M', 'P'}
#ifdef GAME_LOOM
#define SAVE_V3_VERSION 6              /* (12 characters: actor.h) */
#else
#define SAVE_V3_VERSION 5        /* (5: 256 bytes of actor remap, not 768) */
#endif
#define SAVE_NAME_LEN   16

#ifdef SCUMM_V3
#include <stdint.h>
/* The strings (script_v3_str.c), for script_v3_state.c. */
#ifdef GAME_MONKEY
#define V3_STR_N 20                     /* strings alive at once */
#else
#define V3_STR_N 14
#endif
typedef struct { uint8_t id, size; char *p; } v3_str_t;
extern v3_str_t v3_str_tab[V3_STR_N];

/* What a v3 or v4 saved game holds after the parts it shares with v2
 * (script_v3_state.c): write it, read it (zeros, so nothing, in a game saved
 * before it was kept), rebuild what it needs once the room is loaded, and
 * clear it for a restart. */
void v3_state_save(void);
void v3_state_load(void);
void v3_state_fixup(void);
void v3_state_reset(void);

/* script_v3_save.c: the strings and the verbs' names in the saved game, and
 * for a restart the strings freed and
 * the sentences, userput and inventory scroll cleared. */
void v3_names_io(uint8_t loading);
void v3_names_reset(void);

/* script_v3_data.c, for script_v3_state.c */
uint8_t *script_state_at(uint8_t which);
void script_state_copy(uint8_t *to, const uint8_t *from, uint8_t n);
void script_state_reset(void);

/* sound_coco.c: the sound a saved game starts again (SOUND_NONE: none) */
uint8_t sound_coco_playing(void);
/* ...and starting it. (Not sound_play: sound.h, the player's own header, makes
 * that name the player's.) */
void sound_coco_resume(uint8_t id);

#ifdef GAME_MONKEY
uint8_t v4_save_menu(void);             /* script_v4_menu.c: F1; 0: not taken */
#endif
#endif

#endif
