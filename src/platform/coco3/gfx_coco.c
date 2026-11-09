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
 *   - Actors (M6): each is drawn into a canvas (actor_asm.asm), masked
 *     against the view mask (the room mask with drawn objects' masks over
 *     it), and put on the screen over the composite. Before that, the
 *     places where actors were last time are restored from the composite,
 *     unless the whole play area is being copied anyway.
 *   - Actor palettes become remap tables: palette p maps colour c to
 *     actor_remap[p][c] (colour 1 is black by default, palette 15 is the
 *     dark-room palette).
 *
 *   - The cursor (M7) is drawn in software on the screen being shown, from
 *     the main loop (gfx_cursor_refresh, called while the engine waits for
 *     the next frame); everything that draws on that screen hides it first.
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
#include <string.h>
#include "vm.h"
#include "resource.h"
#include "platform.h"
#include "memmap.h"
#include "room.h"
#include "map.h"
#include "actorgfx.h"
#include "gime.h"
#include "cursor.h"
#include "input.h"

#define SCR_A       BLK_SCREEN_A
#define SCR_B       BLK_SCREEN_B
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

/* ---- actors --------------------------------------------------------------- */

#define MAX_DRAWN 8
static uint8_t  actor_remap[16][16];
static uint8_t  act_n;                 /* actors drawn since the last reset */
static uint16_t act_canvas[MAX_DRAWN];
static int16_t  act_x[MAX_DRAWN];      /* play-area position */
static int16_t  act_y[MAX_DRAWN];
static uint8_t  act_w[MAX_DRAWN];
static uint8_t  act_h[MAX_DRAWN];
static uint8_t  act_pal[MAX_DRAWN];
static uint16_t canvas_next;
/* Two screens: the play area is drawn on the one not shown, then they are
 * flipped at vsync. Each keeps the rectangles of the actors drawn on it and
 * whether it still needs the whole composite (after a change). */
static uint8_t  front;                 /* 0: A shown, 1: B shown */
static uint8_t  shown_n[2];
static int16_t  shown_x[2][MAX_DRAWN];
static int16_t  shown_y[2][MAX_DRAWN];
static uint8_t  shown_w[2][MAX_DRAWN];
static uint8_t  shown_h[2][MAX_DRAWN];
static uint8_t  needs_full[2];
/* Parts of the composite that changed (an object redrawn), still to be
 * copied to each screen; more than DIRTY_MAX means a full redraw. */
extern volatile uint8_t flip_pending;  /* engine_coco.c: the vsync IRQ flips */
extern uint16_t flip_addr8;
#define DIRTY_MAX 4
static uint8_t  dirty_n[2];
static uint8_t  dirty_s0[DIRTY_MAX], dirty_ns[DIRTY_MAX], dirty_r0[DIRTY_MAX], dirty_nr[DIRTY_MAX];
static uint8_t  dirty_base[2];         /* first entry each screen still needs */
static uint8_t  dirty_count;

static uint8_t clip_rect(int16_t x, int16_t y, uint8_t w, uint8_t h,
                         uint8_t *s0, uint8_t *ns, uint8_t *r0, uint8_t *nr);
static uint8_t comp_changed;          /* the composite was rebuilt */

static void mark_dirty(uint8_t s0, uint8_t ns, uint8_t r0, uint8_t nr)
{
  if (dirty_count >= DIRTY_MAX) {
    comp_changed = 1;                  /* too many: redraw all */
    return;
  }
  dirty_s0[dirty_count] = s0;
  dirty_ns[dirty_count] = ns;
  dirty_r0[dirty_count] = r0;
  dirty_nr[dirty_count] = nr;
  ++dirty_count;
}
/* Flashlight (Zak's dark rooms): only a window around the cursor shows. */
static uint8_t  fl_on, fl_x, fl_y, fl_w, fl_h;
static uint8_t  view_left;             /* first visible room strip */

static uint16_t obj_src[MAX_OBJ];
static uint8_t  obj_w[MAX_OBJ];
static uint8_t  obj_h[MAX_OBJ];
static uint8_t  next_obj_slot;
static uint8_t  room_strip_count;
static uint16_t first_header;      /* heap offset of the room's first object header */
static uint8_t  text_chr[KEPT_ROWS][TEXT_COLS];
static uint8_t  text_col[KEPT_ROWS][TEXT_COLS];
static char     cell[TEXT_COLS + 1];

/* ---- cursor ------------------------------------------------------------ */

static uint8_t  cur_shown;
static uint16_t cur_x;
static uint8_t  cur_y, cur_colour;
static uint8_t  cur_ready;

void gfx_cursor_hide(void)
{
  if (cur_shown) {
    cursor_erase();
    cur_shown = 0;
  }
}

void gfx_cursor_refresh(void)
{
  uint8_t colour;
  if (!cur_ready) {
    cursor_init();
    cur_ready = 1;
  }
  if (!(ui_state & UI_FLAGS_ENABLE_CURSOR)) {
    gfx_cursor_hide();
    return;
  }
  colour = cursor_cycle_colour();
  if (cur_shown && cur_x == input_cursor_x && cur_y == input_cursor_y && cur_colour == colour) {
    return;
  }
  gfx_cursor_hide();
  cur_x = input_cursor_x;
  cur_y = input_cursor_y;
  cur_colour = colour;
  cursor_draw(front ? SCR_B : SCR_A, cur_x, cur_y, colour);
  cur_shown = 1;
}

/* ---- text ----------------------------------------------------------- */

static void clear_rows(uint8_t first, uint8_t count)
{
  uint8_t r, c;
  gfx_cursor_hide();
  video_fill_rect(SCR_A, 0, (uint16_t)first * 8, 320, (uint16_t)count * 8, 0);
  video_fill_rect(SCR_B, 0, (uint16_t)first * 8, 320, (uint16_t)count * 8, 0);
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
  gfx_cursor_hide();
  while (n) {
    uint8_t colour = text_col[ky][x];
    uint8_t k = 0;
    while (k < n && text_col[ky][x + k] == colour) {
      cell[k] = (char)text_chr[ky][x + k];
      ++k;
    }
    cell[k] = 0;
    text_draw(SCR_A, x, y, cell, colour, 0);     /* text goes on both screens */
    text_draw(SCR_B, x, y, cell, colour, 0);
    x += k;
    n -= k;
  }
}

/* ---- text in the play area ----------------------------------------------
 * Verbs can sit in the play area (the save screen's "Game A".."Game J").
 * They are kept here and drawn over the play area after every redraw. */
#define OV_MAX  12
#define OV_LEN  20
static uint8_t ov_n;
static uint8_t ov_x[OV_MAX], ov_y[OV_MAX], ov_col[OV_MAX];
static char    ov_text[OV_MAX][OV_LEN + 1];

static void overlay_draw(uint8_t scr, uint8_t i)
{
  text_draw(scr, ov_x[i], ov_y[i], ov_text[i], ov_col[i], 0);
}

static void overlay_put(uint8_t x, uint8_t y, const char *s, uint8_t n, uint8_t colour)
{
  uint8_t i, k;
  for (i = 0; i < ov_n && !(ov_x[i] == x && ov_y[i] == y); ++i) {
  }
  if (i == OV_MAX) {
    return;
  }
  if (i == ov_n) {
    ++ov_n;
  }
  for (k = 0; k < n && k < OV_LEN; ++k) {
    ov_text[i][k] = s[k];
  }
  ov_text[i][k] = 0;
  ov_x[i] = x;
  ov_y[i] = y;
  ov_col[i] = colour;
  gfx_cursor_hide();
  overlay_draw(SCR_A, i);
  overlay_draw(SCR_B, i);
}

static void put_text(uint8_t x, uint8_t y, const char *s, uint8_t n, uint8_t colour)
{
  uint8_t i, start = x;
  if (y >= 2 && y < 18) {
    overlay_put(x, y, s, n, colour);    /* in the play area */
    return;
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
  if (y >= TEXT_ROWS) {
    return;
  }
  if (y >= 2 && y < 18) {
    for (i = 0; i < ov_n; ++i) {
      if (ov_x[i] == x && ov_y[i] == y) {
        ov_col[i] = colour;
        gfx_cursor_hide();
        overlay_draw(SCR_A, i);
        overlay_draw(SCR_B, i);
      }
    }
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
  if (ov_n) {                           /* verbs in the play area go too */
    ov_n = 0;
    comp_changed = 1;
  }
}

void gfx_clear_inventory(void)
{
  clear_rows(22, 3);
}

/* ---- room ------------------------------------------------------------- */

void gfx_init(void)
{
  uint8_t i;
  gfx_reset_palettes();
  for (i = 0; i < 16; ++i) {
    actor_remap[15][i] = i == 12 ? 0 : 8;   /* actors in the dark */
    actor_remap[0][i] = i;
    actor_remap[14][i] = i;
  }
}

void gfx_start(void)
{
  uint8_t i;
  for (i = 0; i < 4; ++i) {
    mmu_fill_block(SCR_A + i, 0x00);
    mmu_fill_block(SCR_B + i, 0x00);
  }
  cur_shown = 0;
  video_init(SCR_A);
  front = 0;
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
  view_left = left;
  /* With the flashlight (lights 12) the composite keeps the lit room: the
   * window shows it and the rest of the play area is cleared on screen. */
  if ((lights || vm_state.variables_lo[VAR_CURRENT_LIGHTS] == 12) && room_strip_count) {
    room_copy_strips(BLK_ROOM_BITMAP, left, COMP, 0, VIEW_STRIPS);
  }
  else {
    room_clear_strips(COMP, 0, VIEW_STRIPS);
  }
  if (room_strip_count) {
    view_mask_copy(left);
  }
  comp_changed = 1;
  num_objects_drawn = 0;
}

#ifdef GAME_MM
/* Maniac Mansion's engine passes the screen position directly. */
void gfx_draw_object(uint8_t local_id, int8_t screen_x, int8_t y)
#else
void gfx_draw_object(uint8_t local_id, uint8_t x, uint8_t y, int8_t screen_x)
#endif
{
  uint16_t src, end;
  if (local_id >= next_obj_slot || !obj_w[local_id] || !obj_h[local_id]) {
    return;
  }
  if (screen_x >= VIEW_STRIPS || screen_x + (int8_t)obj_w[local_id] <= 0 || (uint8_t)y >= 16) {
    return;
  }
  src = obj_src[local_id];
  room_block = COMP;
  room_strips = VIEW_STRIPS;
  end = room_decode(HEAP_BLOCK(src), HEAP_OFF(src), (uint8_t)screen_x, (uint8_t)(y * 8),
                    (uint16_t)obj_w[local_id] * 8, (uint8_t)(obj_h[local_id] * 8));
  room_block = BLK_ROOM_BITMAP;
  room_strips = ROOM_MAX_STRIPS;
  /* its mask follows the picture: it replaces the room's under the object */
  view_mask_object(HEAP_BLOCK(src), end, (uint8_t)screen_x, (uint8_t)(y * 8),
                   obj_w[local_id], (uint8_t)(obj_h[local_id] * 8));
  {
    uint8_t s0, ns, r0, nr;              /* only its rectangle needs copying */
    if (clip_rect((int16_t)screen_x * 8, (int16_t)y * 8, (uint8_t)(obj_w[local_id] * 8),
                  (uint8_t)(obj_h[local_id] * 8), &s0, &ns, &r0, &nr)) {
      mark_dirty(s0, ns, r0, nr);
    }
  }
  ++num_objects_drawn;
}

void gfx_free_unused_objects(void)
{
}

/* Strips and rows of the play area that a rectangle covers (clipped);
 * 0 if none. */
static uint8_t clip_rect(int16_t x, int16_t y, uint8_t w, uint8_t h,
                         uint8_t *s0, uint8_t *ns, uint8_t *r0, uint8_t *nr)
{
  int16_t x2 = x + w, y2 = y + h;
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  if (x2 > 320) x2 = 320;
  if (y2 > ROOM_ROWS) y2 = ROOM_ROWS;
  if (x >= x2 || y >= y2) {
    return 0;
  }
  *s0 = (uint8_t)(x >> 3);
  *ns = (uint8_t)(((x2 + 7) >> 3) - *s0);
  *r0 = (uint8_t)y;
  *nr = (uint8_t)(y2 - y);
  return 1;
}

/* ---- fades -------------------------------------------------------------
 * MEGASPUTM's fades close and open a box over the play area in 20 steps,
 * one a frame: 8-pixel rows and 8-pixel columns, rows stopping at the
 * middle 7 steps in. Fading out blanks each ring of the shown screen
 * (its play area is in its first three blocks, mapped at slots 4-6);
 * fading in copies each ring of the new room from the composite with
 * comp_restore, and the update then flips to the full picture. */

static uint8_t fade_pending;

static void ring_clear(uint8_t r, uint8_t c)
{
  uint8_t y, y0 = (uint8_t)(r * 8), y1 = (uint8_t)((15 - r) * 8), w = (uint8_t)(160 - 8 * c);
  uint8_t *p;
  for (y = 0; y < 8; ++y) {
    memset((uint8_t *)DATA_WINDOW_ADDR + (uint16_t)(ROOM_SCREEN_ROW + y0 + y) * 160 + c * 4, 0, w);
    memset((uint8_t *)DATA_WINDOW_ADDR + (uint16_t)(ROOM_SCREEN_ROW + y1 + y) * 160 + c * 4, 0, w);
  }
  p = (uint8_t *)DATA_WINDOW_ADDR + (uint16_t)(ROOM_SCREEN_ROW + y0 + 8) * 160 + c * 4;
  for (y = (uint8_t)(y0 + 8); y < y1; ++y, p += 160) {
    *(uint32_t *)p = 0;
    *(uint32_t *)(p + (uint8_t)(156 - 8 * c)) = 0;
  }
}

/* in: 1 to open onto the composite, 0 to close to black. */
static void fade(uint8_t in)
{
  uint8_t saved[MAP_DS_SAVE_SIZE];
  uint8_t dst;
  uint8_t r, c, step;
  while (flip_pending) {               /* draw on what is really shown */
  }
  dst = front ? SCR_B : SCR_A;
  gfx_cursor_hide();
  map_save_ds(saved);
  for (step = 0; step < 20; ++step) {
    c = in ? (uint8_t)(19 - step) : step;
    r = c < 7 ? c : 7;
    if (in) {
      uint8_t w = (uint8_t)(40 - 2 * c), y0 = (uint8_t)(r * 8), h = (uint8_t)(128 - 16 * r);
      comp_restore(c, w, y0, 8, dst);
      comp_restore(c, w, (uint8_t)(y0 + h - 8), 8, dst);
      if (h > 16) {
        comp_restore(c, 1, (uint8_t)(y0 + 8), (uint8_t)(h - 16), dst);
        comp_restore((uint8_t)(39 - c), 1, (uint8_t)(y0 + 8), (uint8_t)(h - 16), dst);
      }
    }
    else {
      mmu_map(SLOT_DATA0, dst);
      mmu_map(SLOT_DATA1, dst + 1);
      mmu_map(SLOT_DATA2, dst + 2);
      ring_clear(r, c);
    }
    platform_wait_vsync();
  }
  map_restore_ds(saved);
  needs_full[0] = needs_full[1] = 1;
}

/* The switch happens in the vsync interrupt (engine_coco.c), so the
 * game carries on meanwhile; the next update waits for it if need be. */
static void show_screen(uint8_t screen_block)
{
  gfx_cursor_hide();                  /* it is on the screen going away */
  flip_addr8 = (uint16_t)screen_block << 10;   /* (block * 8192) / 8 */
  flip_pending = 1;
}
void gfx_update_main_screen(void)
{
  uint8_t i, s0, ns, r0, nr;
  uint8_t b = (uint8_t)(front ^ 1);
  uint8_t scr = b ? SCR_B : SCR_A;
  if (comp_changed) {
    needs_full[0] = needs_full[1] = 1;
    comp_changed = 0;
    dirty_count = dirty_base[0] = dirty_base[1] = 0;
  }
  while (flip_pending) {                /* the last flip happens at vsync */
  }
  if (fl_on) {                          /* darkness, then the lit window */
    screen_clear(0, ROOM_ROWS, scr);
    comp_restore(fl_x, fl_w, fl_y, fl_h, scr);
    needs_full[0] = needs_full[1] = 1;  /* (the next normal update redraws all) */
    shown_n[b] = 0;
  }
  else if (needs_full[b]) {
    room_block = COMP;
    room_blit(0, scr, ROOM_SCREEN_ROW, 0);
    room_block = BLK_ROOM_BITMAP;
    needs_full[b] = 0;
    dirty_base[b] = dirty_count;
  }
  else {
    for (i = dirty_base[b]; i < dirty_count; ++i) {
      comp_restore(dirty_s0[i], dirty_ns[i], dirty_r0[i], dirty_nr[i], scr);
    }
    dirty_base[b] = dirty_count;
    for (i = 0; i < shown_n[b]; ++i) {
      if (clip_rect(shown_x[b][i], shown_y[b][i], shown_w[b][i], shown_h[b][i], &s0, &ns, &r0, &nr)) {
        comp_restore(s0, ns, r0, nr, scr);
      }
    }
  }
  for (i = 0; i < act_n; ++i) {
    actor_put(act_canvas[i], act_w[i], act_h[i], act_x[i], act_y[i], scr);
    shown_x[b][i] = act_x[i];
    shown_y[b][i] = act_y[i];
    shown_w[b][i] = act_w[i];
    shown_h[b][i] = act_h[i];
  }
  shown_n[b] = act_n;
  for (i = 0; i < ov_n; ++i) {
    overlay_draw(scr, i);
  }
  if (fade_pending) {                   /* the iris opens on the new picture */
    fade_pending = 0;
    fade(1);
  }
  show_screen(scr);
  front = b;
  if (dirty_base[0] == dirty_count && dirty_base[1] == dirty_count) {
    dirty_count = dirty_base[0] = dirty_base[1] = 0;   /* both screens have them */
  }
}

/* ---- palettes, flashlight, actors -------------------------------------- */

void gfx_copy_palette(uint8_t dst_palette, uint8_t src_idx, uint8_t dst_idx)
{
  if ((dst_palette & 15) == 14) {      /* the room's colours: the GIME's */
    platform_room_colour(dst_idx, src_idx);
    return;
  }
  actor_remap[dst_palette & 15][dst_idx & 15] = src_idx & 15;
}
void fwd_gfx_copy_palette(uint8_t dst_palette, uint8_t src_idx, uint8_t dst_idx)
{
  gfx_copy_palette(dst_palette, src_idx, dst_idx);
}
void gfx2_fade_in(void)
{
  fade_pending = 1;                    /* done by the next update */
}
void gfx2_fade_out(void)
{
  fade_pending = 0;
  fade(0);
}
void gfx2_update_flashlight(void)
{
  /* MEGASPUTM's window: flashlight_width characters by flashlight_height
   * x 8 rows, centred on the cursor and kept inside the play area. */
  uint8_t w = vm_state.flashlight_width, h = (uint8_t)(vm_state.flashlight_height * 8);
  int16_t x = (int16_t)(input_cursor_x >> 3) - (w >> 1);
  int16_t y = (int16_t)input_cursor_y - ROOM_SCREEN_ROW - (h >> 1);
  if (x < 0) x = 0;
  if (x > VIEW_STRIPS - w) x = VIEW_STRIPS - w;
  if (y < 0) y = 0;
  if (y > ROOM_ROWS - h) y = ROOM_ROWS - h;
  if (!fl_on || x != fl_x || y != fl_y || w != fl_w || h != fl_h) {
    fl_on = 1;
    fl_x = (uint8_t)x;
    fl_y = (uint8_t)y;
    fl_w = w;
    fl_h = h;
    gfx_update_main_screen();
  }
}
void gfx_reset_actor_palette(uint8_t palette_idx)
{
  uint8_t i;
  for (i = 0; i < 16; ++i) {
    actor_remap[palette_idx & 15][i] = i == 1 ? 0 : i;
  }
}
void gfx_reset_palettes(void)
{
  uint8_t p;
  for (p = 1; p < 14; ++p) {
    gfx_reset_actor_palette(p);
  }
}
void gfx_reset_room_palette(void)
{
  platform_reset_colours();
}

/* Saved games keep the actor palettes (the remap tables; 256 of the 768
 * bytes MEGASPUTM saves for its palette registers). */
void gfx_get_remap(uint8_t *dst)
{
  memcpy(dst, actor_remap, sizeof actor_remap);
}
void gfx_set_remap(const uint8_t *src)
{
  memcpy(actor_remap, src, sizeof actor_remap);
}
void gfx_enable_flashlight(void)
{
  fl_on = 1;
}
void gfx_disable_flashlight(void)
{
  fl_on = 0;
  comp_changed = 1;
}
void gfx_flashlight_irq_update(uint8_t enable) { (void)enable; }

#ifdef GAME_MM
uint8_t gfx_prepare_actor_drawing(int16_t pos_x, int8_t pos_y,
                                  uint8_t width, uint8_t height, uint8_t palette)
#else
uint8_t gfx_prepare_actor_drawing(uint8_t rrb_idx, int16_t pos_x, int8_t pos_y,
                                  uint8_t width, uint8_t height, uint8_t palette)
#endif
{
  int16_t sx = pos_x - (int16_t)view_left * 8;
  uint16_t size = (uint16_t)width * height;
#ifndef GAME_MM
  (void)rrb_idx;
#endif
  if (act_n >= MAX_DRAWN) return 0;
  if (!width || !height) return 0;
  if (sx >= 320 || sx + width <= 0) return 0;
  /* (pos_y is at most 127: no check for the bottom. CMOC compares an
   * int8_t with 128 as with -128.) */
  if ((int16_t)pos_y + (int16_t)height <= 0) return 0;
  if (size > CANVAS_BYTES - canvas_next) return 0;
  act_canvas[act_n] = canvas_next;
  act_x[act_n] = sx;
  act_y[act_n] = pos_y;
  act_w[act_n] = width;
  act_h[act_n] = height;
  act_pal[act_n] = palette & 15;
  canvas_clear(canvas_next, size);
  canvas_next += size;
  ++act_n;
  return 1;
}

void gfx_draw_actor_cel(uint8_t xpos, uint8_t ypos, struct costume_cel *cel_data, uint8_t mirror)
{
  uint8_t i = (uint8_t)(act_n - 1);
  actor_cel(act_canvas[i], act_h[i], xpos, ypos, (const uint8_t *)cel_data, mirror,
            actor_remap[act_pal[i]]);
}

void gfx_apply_actor_masking(int16_t xpos, int8_t ypos, uint8_t masking)
{
  uint8_t i = (uint8_t)(act_n - 1);
  (void)xpos; (void)ypos; (void)masking;
  actor_mask(act_canvas[i], act_w[i], act_h[i], act_x[i], act_y[i]);
}

void gfx_finalize_actor_drawing(void) {}

void gfx_reset_actor_drawing(void)
{
  act_n = 0;
  canvas_next = 0;
}

void gfx_update_cursor(uint8_t snail_override)
{
  (void)snail_override;
  gfx_cursor_refresh();
}
/* ---- help screen (the 0 key) --------------------------------------------
 * MEGASPUTM's help screen, cut to 40 columns and the CoCo's keys. The
 * caller has cleared the text areas and faded the play area out; this
 * writes on the shown screen, waits for a key with interrupts on (the
 * caller turns them off for the MEGA65's mapping), then blanks what it
 * wrote. The caller redraws everything after. */

void __enable_interrupts(void);
void __disable_interrupts(void);


static uint8_t help_scr;

static void help_line(uint8_t y, uint8_t colour, const char *t)
{
  strcpy(cell, t);                     /* text_draw borrows this bank */
  text_draw(help_scr, 1, y, cell, colour, 0);
}

void gfx_helpscreen(void)
{
  uint8_t y = 1;
  while (flip_pending) {
  }
  help_scr = front ? SCR_B : SCR_A;
  gfx_cursor_hide();
  screen_clear(0, ROOM_ROWS, help_scr);
  help_line(y++, 14, "SPUTM-CoCo");
  help_line(y++, 15, "MEGASPUTM for the Tandy CoCo 3");
  ++y;
  help_line(y++, 11, "MEGASPUTM by");
  help_line(y++, 15, " Robert Steffens (kibo),");
  help_line(y++, 15, " Daniel England (M3wP)");
  help_line(y++, 11, "Thanks to the ScummVM team");
  ++y;
  help_line(y++, 11, "Keys");
#ifdef GAME_MM
  help_line(y++, 15, "1 2 3       Select kid");
#endif
  help_line(y++, 15, "5           Load/save game");
  help_line(y++, 15, "8           Restart game");
  help_line(y++, 15, "BREAK       Skip cutscene");
  help_line(y++, 15, ", .         Change text rate");
  help_line(y++, 15, "SPACE       Pause game");
  help_line(y++, 15, "ENTER       Execute sentence");
  help_line(y++, 15, "Q-T A-G Z-B Verbs, by row");
  help_line(y++, 15, "U J I O K L Inventory");
  help_line(y++, 15, "Arrows      Move cursor");
  help_line(y++, 15, "CLEAR       Click (left button)");
  help_line(y++, 15, "Joystick or mouse: right port");
  ++y;
  help_line(y++, 14, "Press a key");
  input_key_pressed = 0;
  __enable_interrupts();
  while (!input_key_pressed) {
    platform_wait_vsync();
  }
  input_key_pressed = 0;
  __disable_interrupts();
  memset(cell, ' ', 39);
  cell[39] = 0;
  while (y) {
    text_draw(help_scr, 1, --y, cell, 0, 0);
  }
  needs_full[0] = needs_full[1] = 1;
}

#ifdef GAME_MM
/* Calls that Maniac Mansion's engine has in its gfx module. */
uint8_t irq_wait_for_jiffy_timer(void);
void irq_wait_vsync(void);
uint8_t gfx_wait_for_jiffy_timer(void) { return irq_wait_for_jiffy_timer(); }
void gfx_wait_vsync(void) { irq_wait_vsync(); }
void gfx_fade_out(void) { gfx2_fade_out(); }
void gfx_update_flashlight(void) { gfx2_update_flashlight(); }
/* actor.c copies a default colour into an actor's palette through these:
 * on the CoCo the "colour" passed along is the colour's index, and an
 * actor palette is a remap table. */
void gfx_get_palette(uint8_t palette, uint8_t col_idx, uint8_t *r, uint8_t *g, uint8_t *b)
{
  (void)palette;
  *r = *g = *b = col_idx & 15;
}
void gfx_set_palette(uint8_t palette, uint8_t col_idx, uint8_t r, uint8_t g, uint8_t b)
{
  (void)g; (void)b;
  actor_remap[palette & 15][col_idx & 15] = r;
}
#endif
