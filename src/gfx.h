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
#if defined(SCUMM_V3) && defined(_CMOC_VERSION_)
typedef int16_t gfx_actor_y_t;
#else
typedef int8_t gfx_actor_y_t;
#endif
#ifdef SCUMM_V3
void gfx_draw_actor_cel_scaled(uint8_t x, uint8_t y, struct costume_cel *cel,
    uint8_t mirror, uint8_t sx, uint8_t sy, uint8_t px, uint8_t py);
#endif

#ifdef GAME_MM
/* Style IDs are bytes at the platform boundary; enum constants name them. */
enum text_style {
  TEXT_STYLE_NORMAL,
  TEXT_STYLE_HIGHLIGHTED,
  TEXT_STYLE_SENTENCE,
  TEXT_STYLE_INVENTORY,
  TEXT_STYLE_INVENTORY_ARROW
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
void gfx_clear_bg_image(void);
void gfx_decode_bg_image(uint8_t __huge *src, uint16_t width);
void gfx_decode_masking_buffer(uint16_t bg_masking_offset, uint16_t width);
void gfx_set_object_image(uint8_t __huge *src, uint8_t width, uint8_t height);
void gfx_clear_dialog(void);
void gfx_print_dialog(uint8_t color, const char *text, uint8_t num_chars);
#ifdef SCUMM_V3
/* A fixed room's top band (picture rows 0..15 of a 144-row v3 room, v3gfx.py
 * split_picture): decoded from src and shown under the dialog rows. A room
 * change (gfx_clear_bg_image) removes it. */
void gfx_set_band(uint8_t __huge *src);
/* Rows 128.. of a fixed room (its bottom band, `rows` of them), shown over
 * the interface while the game's screen(16, bottom) is a tall one. */
void gfx_set_band_bottom(uint8_t __huge *src, uint8_t rows);
void gfx_set_screen(uint8_t top, uint8_t bottom);
#endif
void gfx_draw_bg(uint8_t lights);
void gfx_draw_object(uint8_t local_id, uint8_t x, uint8_t y, int8_t screen_x);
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
#else
enum text_color {
  TEXT_STYLE_NORMAL = 0x02,
  TEXT_STYLE_HIGHLIGHTED = 0x0e,
  TEXT_STYLE_SENTENCE = 0x0d,
  TEXT_STYLE_INVENTORY = 0x0d,
  TEXT_STYLE_INVENTORY_ARROW = 0x01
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
#endif



