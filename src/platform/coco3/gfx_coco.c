/* SPUTM-CoCo - the engine's graphics calls (src/gfx.h) on the CoCo 3
 *
 * MEGASPUTM draws with the MEGA65's character modes; this file keeps its
 * function names and does the same jobs with the room graphics routines
 * (room_asm.asm):
 *
 *   - gfx_decode_bg_image decodes the room picture once into the room
 *     bitmap (BLK_ROOM_BITMAP), gfx_decode_masking_buffer its mask.
 *   - A redraw builds the composite (BLK_OBJECT_CACHE): gfx_draw_bg copies
 *     the 40 visible strips into it, gfx_draw_object decodes each visible
 *     object over them, and gfx_update_main_screen copies it to the screen.
 *     The room bitmap is never drawn on, so an object that goes away only
 *     needs a redraw.
 *   - Text goes straight to the screen in the 8x8 font. A copy of the text
 *     rows is kept so a highlight change can redraw words in a new colour.
 *
 * Not yet (later milestones): actors (M6), the cursor, flashlight and
 * palette fades (M7), double buffering (M8).
 *
 * A "huge pointer" from the engine is an offset into the resource heap
 * (see memory.h), turned into a block and an offset here.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "gfx.h"
#include "vm.h"
#include "resource.h"
#include "platform.h"
#include "memmap.h"
#include "room.h"
#include "map.h"

#define SCR         BLK_SCREEN_A
#define COMP        BLK_OBJECT_CACHE
#define VIEW_STRIPS 40
#define TEXT_ROWS   25
#define TEXT_COLS   40
#define KEPT_ROWS   9      /* rows with text: dialog 0-1, sentence to inventory 18-24 */
#define KEPT(row)   ((row) < 2 ? (row) : (row) - 16)
#define MAX_OBJ     MAX_OBJECTS

#define HEAP_BLOCK(p) ((uint8_t)(BLK_HEAP_FIRST + ((uint16_t)(p) >> 13)))
#define HEAP_OFF(p)   ((uint16_t)(p) & 0x1FFF)

uint8_t num_objects_drawn;

static uint16_t obj_src[MAX_OBJ];
static uint8_t  obj_w[MAX_OBJ];
static uint8_t  obj_h[MAX_OBJ];
static uint8_t  next_obj_slot;
static uint8_t  room_strip_count;
static uint16_t first_header;      /* heap offset of the room's first object header */
static uint8_t  text_chr[KEPT_ROWS][TEXT_COLS];
static uint8_t  text_col[KEPT_ROWS][TEXT_COLS];
static char     cell[TEXT_COLS + 1];

/* ---- text ----------------------------------------------------------- */

static void clear_rows(uint8_t first, uint8_t count)
{
  uint8_t r, c;
  video_fill_rect(SCR, 0, (uint16_t)first * 8, 320, (uint16_t)count * 8, 0);
  for (r = first; r < first + count; ++r) {
    if (r >= 2 && r < 18) {
      continue;
    }
    for (c = 0; c < TEXT_COLS; ++c) {
      text_chr[KEPT(r)][c] = ' ';
    }
  }
}

/* Draw cells x..x+n-1 of a row from the text copy, one run per colour. */
static void redraw_cells(uint8_t x, uint8_t y, uint8_t n)
{
  uint8_t ky = KEPT(y);
  while (n) {
    uint8_t colour = text_col[ky][x];
    uint8_t k = 0;
    while (k < n && text_col[ky][x + k] == colour) {
      cell[k] = (char)text_chr[ky][x + k];
      ++k;
    }
    cell[k] = 0;
    text_draw(SCR, x, y, cell, colour, 0);
    x += k;
    n -= k;
  }
}

static void put_text(uint8_t x, uint8_t y, const char *s, uint8_t n, uint8_t colour)
{
  uint8_t i, start = x;
  if (y >= 2 && y < 18) {
    return;                             /* not a text row */
  }
  for (i = 0; i < n && x < TEXT_COLS; ++i, ++x) {
    text_chr[KEPT(y)][x] = (uint8_t)s[i];
    text_col[KEPT(y)][x] = colour;
  }
  redraw_cells(start, y, (uint8_t)(x - start));
}

void gfx_clear_dialog(void)
{
  clear_rows(0, 2);
}

void gfx_print_dialog(uint8_t color, const char *text, uint8_t num_chars)
{
  uint8_t i, start = 0, row = 0;
  gfx_clear_dialog();
  for (i = 0; i < num_chars; ++i) {
    if (text[i] == 1 || (i - start == TEXT_COLS && row == 0)) {
      put_text(0, row, text + start, (uint8_t)(i - start), color);
      row = 1;
      start = text[i] == 1 ? (uint8_t)(i + 1) : i;
    }
  }
  put_text(0, row, text + start, (uint8_t)(num_chars - start), color);
}

#ifdef GAME_MM
/* Maniac Mansion's engine names text styles instead of colours. */
static uint8_t style_colour(enum text_style style)
{
  switch (style) {
    case TEXT_STYLE_HIGHLIGHTED:     return 0x0e;
    case TEXT_STYLE_SENTENCE:
    case TEXT_STYLE_INVENTORY:       return 0x0d;
    case TEXT_STYLE_INVENTORY_ARROW: return 0x01;
    default:                         return 0x02;
  }
}
#define TEXT_COLOUR_PARAM enum text_style style
#define TEXT_COLOUR       style_colour(style)
#else
#define TEXT_COLOUR_PARAM uint8_t color
#define TEXT_COLOUR       color
#endif

void gfx_print_interface_text(uint8_t x, uint8_t y, const char *name, TEXT_COLOUR_PARAM)
{
  uint8_t n = 0;
  if (y >= TEXT_ROWS) {
    return;
  }
  while (name[n]) {
    ++n;
  }
  put_text(x, y, name, n, TEXT_COLOUR);
}

void gfx_change_interface_text_style(uint8_t x, uint8_t y, uint8_t size, TEXT_COLOUR_PARAM)
{
  uint8_t i;
  uint8_t colour = TEXT_COLOUR;
  if (y >= TEXT_ROWS || (y >= 2 && y < 18)) {
    return;
  }
  for (i = 0; i < size && x + i < TEXT_COLS; ++i) {
    text_col[KEPT(y)][x + i] = colour;
  }
  redraw_cells(x, y, (uint8_t)(i));
}

void gfx_clear_sentence(void)
{
  clear_rows(18, 1);
}

void gfx_clear_verbs(void)
{
  clear_rows(19, 3);
}

void gfx_clear_inventory(void)
{
  clear_rows(22, 3);
}

/* ---- room ------------------------------------------------------------- */

void gfx_init(void)
{
}

void gfx_start(void)
{
  uint8_t i;
  for (i = 0; i < 4; ++i) {
    mmu_fill_block(SCR + i, 0x00);
  }
  video_init(SCR);
  clear_rows(0, TEXT_ROWS);
}

static void reset_objects(void)
{
  next_obj_slot = 0;
  num_objects_drawn = 0;
}

void gfx_clear_bg_image(void)
{
  room_strip_count = 0;
  reset_objects();
}

/* An object image offset at or past the first object header is no image:
 * the object is a hotspot drawn as part of the background. */
static void find_first_object_header(void)
{
  uint8_t saved[MAP_DS_SAVE_SIZE], n, i;
  uint8_t *room;
  uint16_t first = 0xFFFF;
  map_save_ds(saved);
  room = map_ds_resource(room_res_slot);
  n = room[20];
  for (i = 0; i < n; ++i) {
    uint8_t *p = room + 28 + 2 * (uint16_t)n + 2 * (uint16_t)i;
    uint16_t hdr = p[0] | ((uint16_t)p[1] << 8);       /* lsb, msb */
    if (hdr < first) {
      first = hdr;
    }
  }
  map_restore_ds(saved);
  first_header = (uint16_t)res_get_huge_ptr(room_res_slot) + first;
}

void gfx_decode_bg_image(uint8_t __huge *src, uint16_t width)
{
  find_first_object_header();
  room_block = BLK_ROOM_BITMAP;
  room_strips = ROOM_MAX_STRIPS;
  room_strip_count = (uint8_t)(width / 8);
  room_decode(HEAP_BLOCK(src), HEAP_OFF(src), 0, 0, width, ROOM_ROWS);
  reset_objects();
}

void gfx_decode_masking_buffer(uint16_t bg_masking_offset, uint16_t width)
{
  uint16_t at = (uint16_t)res_get_huge_ptr(room_res_slot) + bg_masking_offset;
  room_decode_mask(HEAP_BLOCK(at), HEAP_OFF(at), (uint8_t)(width / 8));
}

#ifdef GAME_MM
void gfx_set_object_image(uint8_t __huge *src, uint8_t x, uint8_t y, uint8_t width, uint8_t height)
#else
void gfx_set_object_image(uint8_t __huge *src, uint8_t width, uint8_t height)
#endif
{
  if (next_obj_slot >= MAX_OBJ) {
    return;
  }
  obj_src[next_obj_slot] = (uint16_t)src;
  if ((uint16_t)src >= first_header) {
    width = 0;                       /* no image */
  }
  obj_w[next_obj_slot] = width;
  obj_h[next_obj_slot] = height;
  ++next_obj_slot;
}

void gfx_draw_bg(uint8_t lights)
{
  uint8_t left = (uint8_t)(camera_x - 20);
  if (lights && room_strip_count) {
    room_copy_strips(BLK_ROOM_BITMAP, left, COMP, 0, VIEW_STRIPS);
  }
  else {
    room_clear_strips(COMP, 0, VIEW_STRIPS);
  }
  num_objects_drawn = 0;
}

#ifdef GAME_MM
/* Maniac Mansion's engine passes the screen position directly. */
void gfx_draw_object(uint8_t local_id, int8_t screen_x, int8_t y)
#else
void gfx_draw_object(uint8_t local_id, uint8_t x, uint8_t y, int8_t screen_x)
#endif
{
  uint16_t src;
  if (local_id >= next_obj_slot || !obj_w[local_id] || !obj_h[local_id]) {
    return;
  }
  if (screen_x >= VIEW_STRIPS || screen_x + (int8_t)obj_w[local_id] <= 0 || (uint8_t)y >= 16) {
    return;
  }
  src = obj_src[local_id];
  room_block = COMP;
  room_strips = VIEW_STRIPS;
  room_decode(HEAP_BLOCK(src), HEAP_OFF(src), screen_x, (uint8_t)(y * 8),
              (uint16_t)obj_w[local_id] * 8, (uint8_t)(obj_h[local_id] * 8));
  room_block = BLK_ROOM_BITMAP;
  room_strips = ROOM_MAX_STRIPS;
  ++num_objects_drawn;
}

void gfx_free_unused_objects(void)
{
}

void gfx_update_main_screen(void)
{
  room_block = COMP;
  room_blit(0, SCR, ROOM_SCREEN_ROW, 0);
  room_block = BLK_ROOM_BITMAP;
}

/* ---- not yet: palettes and fades (M7), flashlight (M7), actors (M6),
 *      cursor (M7), help screen ------------------------------------------ */

void fwd_gfx_copy_palette(uint8_t dst_palette, uint8_t src_idx, uint8_t dst_idx)
{
  (void)dst_palette; (void)src_idx; (void)dst_idx;
}
void gfx_copy_palette(uint8_t dst_palette, uint8_t src_idx, uint8_t dst_idx)
{
  (void)dst_palette; (void)src_idx; (void)dst_idx;
}
void gfx2_fade_in(void) {}
void gfx2_fade_out(void) {}
void gfx2_update_flashlight(void) {}
void gfx_reset_palettes(void) {}
void gfx_reset_room_palette(void) {}
void gfx_reset_actor_palette(uint8_t palette_idx) { (void)palette_idx; }
void gfx_enable_flashlight(void) {}
void gfx_disable_flashlight(void) {}
void gfx_flashlight_irq_update(uint8_t enable) { (void)enable; }
#ifdef GAME_MM
uint8_t gfx_prepare_actor_drawing(int16_t screen_pos_x, int8_t screen_pos_y,
                                  uint8_t width, uint8_t height, uint8_t palette)
#else
uint8_t gfx_prepare_actor_drawing(uint8_t rrb_idx, int16_t screen_pos_x, int8_t screen_pos_y,
                                  uint8_t width, uint8_t height, uint8_t palette)
#endif
{
#ifndef GAME_MM
  (void)rrb_idx;
#endif
  (void)screen_pos_x; (void)screen_pos_y; (void)width; (void)height; (void)palette;
  return 0;
}
void gfx_draw_actor_cel(uint8_t xpos, uint8_t ypos, struct costume_cel *cel_data, uint8_t mirror)
{
  (void)xpos; (void)ypos; (void)cel_data; (void)mirror;
}
void gfx_apply_actor_masking(int16_t xpos, int8_t ypos, uint8_t masking)
{
  (void)xpos; (void)ypos; (void)masking;
}
void gfx_finalize_actor_drawing(void) {}
void gfx_reset_actor_drawing(void) {}
void gfx_update_cursor(uint8_t snail_override) { (void)snail_override; }
void gfx_helpscreen(void) {}

#ifdef GAME_MM
/* Calls that Maniac Mansion's engine has in its gfx module. */
uint8_t irq_wait_for_jiffy_timer(void);
void irq_wait_vsync(void);
uint8_t gfx_wait_for_jiffy_timer(void) { return irq_wait_for_jiffy_timer(); }
void gfx_wait_vsync(void) { irq_wait_vsync(); }
void gfx_fade_out(void) {}
void gfx_update_flashlight(void) {}
void gfx_get_palette(uint8_t palette, uint8_t col_idx, uint8_t *r, uint8_t *g, uint8_t *b)
{
  (void)palette; (void)col_idx;
  *r = *g = *b = 0;
}
void gfx_set_palette(uint8_t palette, uint8_t col_idx, uint8_t r, uint8_t g, uint8_t b)
{
  (void)palette; (void)col_idx; (void)r; (void)g; (void)b;
}
#endif
