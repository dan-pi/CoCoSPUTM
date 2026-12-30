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

#pragma once

#include "costume.h"
#include <stdint.h>
#if defined(SCUMM_V3)
typedef int16_t gfx_actor_y_t;
#else
typedef int8_t gfx_actor_y_t;
#endif
#ifdef SCUMM_V3
#ifdef GAME_LOOM
#define CROP_ACTORS
typedef int16_t cel_x_t;                /* (a cropped actor's cels may start left of it) */
#define FAR_CELS                        /* costumes longer than the data window */
extern uint16_t gfx_cel_page;           /* where the cel being given starts */
#define SPARE_CANVAS                    /* (memmap.h) */
extern uint8_t canvas_first;            /* the first of the two blocks of the canvas in use */
extern uint8_t gfx_crop_cels;           /* 1: this actor's cels must be cropped */
#else
typedef uint8_t cel_x_t;
#endif
void gfx_draw_actor_cel_scaled(cel_x_t x, uint8_t y, struct costume_cel *cel,
    uint8_t mirror, uint8_t sx, uint8_t sy, uint8_t px, uint8_t py);
#endif

#ifdef GAME_MM
/* Style IDs are bytes at the platform boundary; enum constants name them. */
enum text_style {
  TEXT_STYLE_NORMAL,
  TEXT_STYLE_HIGHLIGHTED,
  TEXT_STYLE_SENTENCE,
  TEXT_STYLE_INVENTORY,
  TEXT_STYLE_INVENTORY_ARROW,
  TEXT_STYLE_DIM
};

// code_init functions
void gfx_init(void);

// code_gfx2 functions
void gfx_update_flashlight(void);

// code_gfx functions
void gfx_start(void);
void gfx_fade_out(void);
uint8_t gfx_wait_for_jiffy_timer(void);
void gfx_wait_vsync(void);
void gfx_reset_palettes(void);
void gfx_get_palette(uint8_t palette, uint8_t col_idx, uint8_t *r, uint8_t *g, uint8_t *b);
void gfx_set_palette(uint8_t palette, uint8_t col_idx, uint8_t r, uint8_t g, uint8_t b);
#ifdef SCUMM_V3
void gfx_reset_actor_palette(uint8_t palette_idx);
#endif
void gfx_clear_bg_image(void);
void gfx_decode_bg_image(uint8_t __huge *src, uint16_t width);
void gfx_decode_masking_buffer(uint16_t bg_masking_offset, uint16_t width);
void gfx_set_object_image(uint8_t __huge *src, uint8_t width, uint8_t height);
void gfx_clear_dialog(void);
void gfx_print_dialog(uint8_t color, const char *text, uint8_t num_chars);
#ifdef SCUMM_V3
/* The game's screen(top, bottom): where the room's picture goes, and how tall. */
void gfx_set_screen(uint8_t top, uint8_t bottom);
void gfx_shake(uint8_t on);                /* (v3) */
/* The text the script puts on the picture (script_v3_text.c, bank 1) changes
 * what the picture shows: redraw it. what: 1 the speech, 2 text that stays;
 * on says whether it is there. */
void gfx_overlay_dirty(uint8_t what, uint8_t on);
/* oldRoomEffect's number: the effect in (low byte) and out (high byte) of the next room change */
void gfx_room_effect(uint16_t a);
/* the effect itself (script_v3_fx.c, bank 5): effect, coming in or going out, the shown screen, the picture's top and height */
void v3_fx_run(uint8_t e, uint8_t in, uint8_t dst, uint8_t top, uint8_t rows);
#endif
void gfx_draw_bg(uint8_t lights);
void gfx_draw_object(uint8_t local_id, uint8_t x, uint8_t y, int8_t screen_x);
#ifndef SCUMM_V3
void gfx_mask_done(void);
#endif
#ifdef V3_PARTIAL
uint8_t gfx_objects_done(void);
#endif
void gfx_enable_flashlight(void);
void gfx_disable_flashlight(void);
void gfx_flashlight_irq_update(uint8_t enable);
uint8_t gfx_prepare_actor_drawing(uint8_t rrb_idx, int16_t screen_pos_x, gfx_actor_y_t screen_pos_y, uint8_t width, uint8_t height, uint8_t palette);
void gfx_draw_actor_cel(uint8_t xpos, uint8_t ypos, struct costume_cel *cel_data, uint8_t mirror);
void gfx_apply_actor_masking(int16_t xpos, gfx_actor_y_t ypos, uint8_t masking);
void gfx_finalize_actor_drawing(void);
void gfx_reset_actor_drawing(void);
void gfx_update_main_screen(void);
void gfx_print_interface_text(uint8_t x, uint8_t y, const char *name, uint8_t style);
void gfx_change_interface_text_style(uint8_t x, uint8_t y, uint8_t size, uint8_t style);
void gfx_clear_sentence(void);
void gfx_clear_verbs(void);
void gfx_clear_inventory(void);
void gfx_helpscreen(void);
void gfx2_fade_in(void);
#else
enum text_color {
  TEXT_STYLE_NORMAL = 0x02,
  TEXT_STYLE_HIGHLIGHTED = 0x0e,
  TEXT_STYLE_SENTENCE = 0x0d,
  TEXT_STYLE_INVENTORY = 0x0d,
  TEXT_STYLE_INVENTORY_ARROW = 0x01,
  TEXT_STYLE_DIM = 0x08
};

extern uint8_t num_objects_drawn;
#endif


void fwd_gfx_copy_palette(uint8_t dst_palette, uint8_t src_idx, uint8_t dst_idx);

#ifndef GAME_MM
// code_init functions
void gfx_init(void);

// code_main functions:
void fwd_gfx_copy_palette(uint8_t dst_palette, uint8_t src_idx, uint8_t dst_idx);

// code_gfx2 functions
void gfx2_fade_in(void);
void gfx2_fade_out(void);
void gfx2_update_flashlight(void);

// code_gfx functions
void gfx_start(void);
void gfx_reset_palettes(void);
void gfx_reset_room_palette(void); 
void gfx_copy_palette(uint8_t dst_palette, uint8_t src_idx, uint8_t dst_idx);
void gfx_reset_actor_palette(uint8_t palette_idx);
void gfx_clear_bg_image(void);
void gfx_decode_bg_image(uint8_t __huge *src, uint16_t width);
void gfx_decode_masking_buffer(uint16_t bg_masking_offset, uint16_t width);
void gfx_set_object_image(uint8_t __huge *src, uint8_t width, uint8_t height);
void gfx_clear_dialog(void);
void gfx_print_dialog(uint8_t color, const char *text, uint8_t num_chars);
void gfx_draw_bg(uint8_t lights);
void gfx_draw_object(uint8_t local_id, uint8_t x, uint8_t y, int8_t screen_x);
#ifndef SCUMM_V3
void gfx_mask_done(void);
#endif
#ifdef V3_PARTIAL
uint8_t gfx_objects_done(void);
#endif
void gfx_free_unused_objects(void);
void gfx_enable_flashlight(void);
void gfx_disable_flashlight(void);
void gfx_flashlight_irq_update(uint8_t enable);
uint8_t gfx_prepare_actor_drawing(uint8_t rrb_idx, int16_t screen_pos_x, gfx_actor_y_t screen_pos_y, uint8_t width, uint8_t height, uint8_t palette);
void gfx_draw_actor_cel(uint8_t xpos, uint8_t ypos, struct costume_cel *cel_data, uint8_t mirror);
void gfx_apply_actor_masking(int16_t xpos, gfx_actor_y_t ypos, uint8_t masking);
void gfx_finalize_actor_drawing(void);
void gfx_reset_actor_drawing(void);
void gfx_update_main_screen(void);
void gfx_print_interface_text(uint8_t x, uint8_t y, const char *name, uint8_t color);
void gfx_change_interface_text_style(uint8_t x, uint8_t y, uint8_t size, uint8_t color);
void gfx_clear_sentence(void);
void gfx_clear_verbs(void);
void gfx_clear_inventory(void);

void gfx_update_cursor(uint8_t snail_override);

void gfx_helpscreen(void);
void gfx2_fade_in(void);
#endif



