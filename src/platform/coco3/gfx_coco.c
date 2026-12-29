/* CoCoSCUM - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* the engine's graphics calls (src/gfx.h) on the CoCo 3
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
 */

#include "gfx.h"
#ifdef HAS_PICVERBS
#include "v3_picverbs.h"
#endif
#include <string.h>
#include "vm.h"
#include "resource.h"
#ifndef SCUMM_V3
#include "v2_objcache.h"
#endif
#include "memory.h"
#include "platform.h"
#include "memmap.h"
#include "room.h"
#include "map.h"
#include "actorgfx.h"
#include "gime.h"
#include "cursor.h"
#include "input.h"
#ifdef SCUMM_V3
#include "actor_scale.h"
#endif
#ifdef SCUMM_V3_FH_LIVE
#include "v3_fullheight_renderer.h"
#include "v3_actor_mask.h"
#include "error.h"
#include "util.h"
extern v3_fullheight_renderer v3_live_renderer;
#ifdef V3_PARTIAL
#include "v3_strip_composite.h"
#endif
static uint8_t fh_top=16, fh_rows=128;
#if SPLIT_SCROLL
extern uint8_t split_row0, split_rows;     /* sound_firq.asm */
#endif
#undef ROOM_ROWS
#undef ROOM_SCREEN_ROW
#define ROOM_ROWS fh_rows
#define ROOM_SCREEN_ROW fh_top
#endif

#define SCR_A       BLK_SCREEN_A
#define SCR_B       BLK_SCREEN_B
#define COMP        BLK_OBJECT_CACHE
#define VIEW_STRIPS 40
#define TEXT_ROWS   25
#define TEXT_COLS   40
#define KEPT_ROWS   9      /* rows with text: dialog 0-1, sentence to inventory 18-24 */
#define KEPT(row)   ((row) < 2 ? (row) : (row) - 16)
/* The screen's text row (and line) for the game's: all but the top three
 * sit SCREEN_YOFF lines down. */
#define TROW(r)     ((uint8_t)((r) < 3 ? (r) : (r)))
#define MAX_OBJ     MAX_OBJECTS

#define HEAP_BLOCK(p) ((uint8_t)(BLK_HEAP_FIRST + ((uint16_t)(p) >> 13)))
#define HEAP_OFF(p)   ((uint16_t)(p) & 0x1FFF)

/* (these two: gfx_low.asm, outside this bank) */
extern uint8_t num_objects_drawn;

/* ---- actors --------------------------------------------------------------- */

#if defined(GAME_LOOM) || defined(GAME_INDY3)
#define MAX_DRAWN 10                   /* (DRAWN_MAX, cursor_asm.asm) */
#else
#define MAX_DRAWN 8
#endif
extern uint8_t  actor_remap[16][16];
static uint8_t  act_n;                 /* actors drawn since the last reset */
static uint16_t act_canvas[MAX_DRAWN];
#ifdef SPARE_CANVAS
static uint8_t spare_for = 0xFF;        /* the actor whose canvas is the spare one */
#define USE_CANVAS(i) canvas_first = (uint8_t)((i) == spare_for ? BLK_SPARE_CANVAS : BLK_ACTOR_WORK)
#else
#define USE_CANVAS(i)
#endif
static int16_t  act_x[MAX_DRAWN];      /* play-area position */
static int16_t  act_y[MAX_DRAWN];
static uint8_t  act_w[MAX_DRAWN];
static uint8_t  act_h[MAX_DRAWN];
#ifdef C64_ACTORS
#include "c64_costume.h"
/* act_w counts canvas columns: of 2 screen pixels for a C64 character */
static uint8_t  act_px[MAX_DRAWN];     /* its width in screen pixels */
#define ACT_PIXELS(i)   act_px[i]
/* (for actor_mask and actor_put: nonzero = half width) */
#define ACT_DRAW_AS(i)  (c64_half = (uint8_t)(act_px[i] - act_w[i]))
#else
#define ACT_PIXELS(i)   act_w[i]
#define ACT_DRAW_AS(i)
#endif
static uint8_t  act_pal[MAX_DRAWN];
static uint16_t canvas_next;
/* The most (in 256-byte pages) each place in the draw order has needed: it
 * keeps that much, so that a walker's changing size doesn't move the canvases
 * after it, which would lose them. */
static uint8_t  ak_room[MAX_DRAWN];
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
#ifdef POSE_CACHE
#include "pose_cache.h"
#endif
extern volatile uint8_t flip_pending;  /* engine_coco.c: the vsync IRQ flips */
extern uint16_t flip_addr8;
extern uint8_t flip_hoff;
#define DIRTY_MAX 16
static uint8_t  dirty[4 * DIRTY_MAX];
#define dirty_s0 dirty
#define dirty_ns (dirty + DIRTY_MAX)
#define dirty_r0 (dirty + 2 * DIRTY_MAX)
#define dirty_nr (dirty + 3 * DIRTY_MAX)
static uint8_t  dirty_base[2];         /* first entry each screen still needs */
static uint8_t  dirty_count;

#ifdef V3_FONTS
static uint8_t txt_new[2];             /* a screen has yet to get the text */
#endif
#ifdef SCUMM_V3
/* The rows of the picture that speech has been drawn over, from its top
 * (band_r1 0: none). */
static uint8_t band_r0, band_r1;

static void band_add(uint8_t y0, uint8_t y1)   /* screen rows, y1 past the end */
{
  uint8_t bottom = (uint8_t)(fh_top + fh_rows);
  if (y0 < fh_top) y0 = fh_top;
  if (y1 > bottom) y1 = bottom;
  if (y0 >= y1) return;
  y0 -= fh_top;
  y1 -= fh_top;
  if (!band_r1 || y0 < band_r0) band_r0 = y0;
  if (y1 > band_r1) band_r1 = y1;
}

/* Have both screens copy those rows again, across the whole view. */
static void band_dirty(void)
{
  if (!band_r1) return;
  if (dirty_count < DIRTY_MAX) {
    dirty_s0[dirty_count] = 0;
    dirty_ns[dirty_count] = 255;
    dirty_r0[dirty_count] = band_r0;
    dirty_nr[dirty_count] = (uint8_t)(band_r1 - band_r0);
    ++dirty_count;
  }
  else {
    needs_full[0] = needs_full[1] = 1;
  }
}
#endif

static uint8_t clip_rect(int16_t x, int16_t y, uint8_t w, uint8_t h,
                         uint8_t *s0, uint8_t *ns, uint8_t *r0, uint8_t *nr);
static uint8_t comp_changed;          /* the composite was rebuilt */

/* ---- hardware scrolling ----------------------------------------------
 * The screens' rows are 256 bytes, 512 pixels (the GIME's virtual line,
 * HVEN), of which 320 show from a horizontal offset. The play area of a
 * screen holds room strips win_left.. at byte 0, so moving the view within
 * the 64 strips from win_left is a change of offset at the flip: only the
 * strips coming into view are copied, not all 40. Rooms of up to 512
 * pixels never move the window; in wider ones it moves (a full redraw)
 * when the view leaves it. The text rows don't scroll: when a screen's
 * offset changes, their text moves along the row with it (text_shift).
 *
 * Positions kept between redraws (changed rectangles, actors) are in room
 * strips and pixels, so they still hold after a scroll. */
#define WIN_STRIPS 64
#define SCROLL_MAX (WIN_STRIPS - VIEW_STRIPS)       /* 24 strips: 96 bytes */
extern uint8_t scr_xoff_a, scr_xoff_b;  /* actor_asm.asm */
void text_shift(uint8_t screen_block, uint8_t from, uint8_t to, uint8_t row0, uint8_t rows);
static uint8_t  win_left;              /* room strip at byte 0 of a row */
static uint8_t  view_off;              /* view_left - win_left, 0-24 */
static uint8_t  buf_view[2];           /* view_left each screen shows */
static uint8_t  room_new = 1;          /* a new room: redraw all */
static uint8_t  bg_lit;                /* the last redraw's lighting */
/* The objects of this redraw and the last (room strip, row, size, image),
 * so a redraw for a scroll only copies the objects that changed. */
#define TRACK_MAX 16
static uint8_t  co_n, po_n, co_over, redraw_open;
#ifndef SCUMM_V3_FH_LIVE
static uint8_t mask_full, mask_direct;  /* (gfx_mask_done) */
static uint8_t mask_strip[VIEW_STRIPS];
#endif
/* (in cursor_asm.asm: this bank's memory) */
extern uint16_t co_src[TRACK_MAX], po_src[TRACK_MAX];
extern uint16_t co_end[TRACK_MAX], po_end[TRACK_MAX];
extern uint8_t  co_x[TRACK_MAX], po_x[TRACK_MAX];
extern uint8_t  co_y[TRACK_MAX], po_y[TRACK_MAX];
extern uint8_t  co_w[TRACK_MAX], po_w[TRACK_MAX];
extern uint8_t  co_h[TRACK_MAX], po_h[TRACK_MAX];
extern uint8_t  po_hit[TRACK_MAX];

/* s0 is a room strip. */
static void mark_dirty(uint8_t s0, uint8_t ns, uint8_t r0, uint8_t nr)
{
  uint8_t i, s1 = (uint8_t)(s0 + ns), r1 = (uint8_t)(r0 + nr);
  /* Mutate only entries neither screen has consumed. Merge along one
   * axis with the other extent identical: no extra pixels are included. */
  i = dirty_base[0] > dirty_base[1] ? dirty_base[0] : dirty_base[1];
  for (; i < dirty_count; ++i) {
    uint8_t e_s1 = (uint8_t)(dirty_s0[i] + dirty_ns[i]);
    uint8_t e_r1 = (uint8_t)(dirty_r0[i] + dirty_nr[i]);
    if (dirty_s0[i] == s0 && dirty_ns[i] == ns &&
        r0 <= e_r1 && r1 >= dirty_r0[i]) {
      if (r0 < dirty_r0[i]) dirty_r0[i] = r0;
      if (r1 < e_r1) r1 = e_r1;
      dirty_nr[i] = (uint8_t)(r1 - dirty_r0[i]);
      return;
    }
    if (dirty_r0[i] == r0 && dirty_nr[i] == nr &&
        s0 <= e_s1 && s1 >= dirty_s0[i]) {
      if (s0 < dirty_s0[i]) dirty_s0[i] = s0;
      if (s1 < e_s1) s1 = e_s1;
      dirty_ns[i] = (uint8_t)(s1 - dirty_s0[i]);
      return;
    }
  }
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
#ifdef GAME_MONKEY
#define NO_FLASHLIGHT                  /* (its scripts, and the Passport's, only ever put the lights on) */
#define fl_on 0
#else
static uint8_t  fl_on, fl_x, fl_y, fl_w, fl_h;
#endif
static uint8_t  view_left;             /* first visible room strip */

#ifdef V3_PARTIAL
/* A redraw with the view where it was keeps the composite and rebuilds only
 * the strips whose objects changed. The objects are gone through twice:
 * first for a signature of those on each strip, then to draw them. */
static uint16_t strip_sig[VIEW_STRIPS], strip_was[VIEW_STRIPS];
/* The rows (in cells) the objects cover in each strip, this pass and as last
 * drawn: only those can differ from the room. A bottom of 0: none. */
static uint8_t strip_top[VIEW_STRIPS], strip_bot[VIEW_STRIPS];
static uint8_t was_top[VIEW_STRIPS], was_bot[VIEW_STRIPS];
static uint8_t  collecting;
#endif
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
  cursor_draw(front ? SCR_B : SCR_A, cur_x, (uint8_t)(cur_y), colour);
  cur_shown = 1;
}

/* ---- text ----------------------------------------------------------- */


#if defined(GAME_INDY3) && !defined(V3_FONTS)
static uint8_t v3_ov_active;           /* script_v3_text.c has text or boxes on show */
static void band_dirty(void);

/* Verbs or inventory on the screen: no room there for speech. */
uint8_t gfx_lower_used(void)
{
  const uint8_t *p = text_chr[KEPT(18)];      /* (rows 18.. lie together) */
  const uint8_t *end = p + (TEXT_ROWS - 18) * TEXT_COLS;
  while (p < end) {
    if (*p++ != ' ') return 1;
  }
  return 0;
}
#endif

static void clear_rows(uint8_t first, uint8_t count)
{
  uint8_t r, c;
  uint16_t y0 = (uint16_t)TROW(first) * 8;
  uint16_t y1 = (uint16_t)TROW(first + count - 1) * 8 + 8;
  gfx_cursor_hide();
#ifdef V3_FONTS
  if (first >= 18 || first + count > 18) v3_verbs_forget(first);
#endif
#ifdef SCUMM_V3_FH_LIVE
  /* a tall picture (Indy 3's notes, 0..200) reaches under the panel: leave
   * it, and copy it again to take away any text on it */
  if (first >= 18 && room_strip_count && y0 < fh_top + fh_rows) {
    comp_changed = 1;
  }
  else if (first < 18 && room_strip_count && y1 > fh_top) {
    /* the picture lies under these rows (Loom's starts at row 0): take
     * the text off by copying those rows of it again */
    r = (uint8_t)y0;
    if (r < fh_top) {
      video_fill_rect(SCR_A, 0, r, 320, fh_top - r, 0);
      video_fill_rect(SCR_B, 0, r, 320, fh_top - r, 0);
    }
    band_add(r, (uint8_t)y1);
    band_dirty();
    band_r1 = 0;
    vm_update_bg();
  }
  else
#endif
  {
    video_fill_rect(SCR_A, 0, y0, 320, y1 - y0, 0);
    video_fill_rect(SCR_B, 0, y0, 320, y1 - y0, 0);
  }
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
    text_draw(SCR_A, x, TROW(y), cell, colour, 0);     /* text goes on both screens */
    text_draw(SCR_B, x, TROW(y), cell, colour, 0);
    x += k;
    n -= k;
  }
}

#ifdef SCUMM_V3
/* The game's screen(top, bottom): where the picture goes and how tall it
 * is (Loom 0..144, Indy 3 16..144, or taller in its cutscenes). */
/* Black rows first..end-1 of both screens (none if end <= first). */
static void blank_left(uint8_t first, uint8_t end)
{
  if (first >= end) return;
  gfx_cursor_hide();
  video_fill_rect(SCR_A, 0, first, 320, (uint16_t)(end - first), 0);
  video_fill_rect(SCR_B, 0, first, 320, (uint16_t)(end - first), 0);
}

/* Something was drawn over the picture on both screens (engine_prompt). */
void gfx_redraw_all(void)
{
  needs_full[0] = needs_full[1] = 1;
  vm_update_bg();
}

void gfx_set_screen(uint8_t top, uint8_t bottom)
{
  uint8_t was_end = (uint8_t)(fh_top + fh_rows);
  if (top > bottom || bottom > 200) return;
#if defined(GAME_INDY3) && !defined(V3_FONTS)
  if (bottom > 144) v3_speech_low = 0;  /* (the picture takes the rows) */
#endif
  /* rows the picture no longer covers would keep its last contents */
  blank_left(fh_top, top < was_end ? top : was_end);
  blank_left(bottom > fh_top ? bottom : fh_top, was_end);
#ifdef V3_FONTS
  v3_verbs_forget(0);
  vm_update_verbs();
  txt_new[0] = txt_new[1] = 1;
#endif
  fh_top = top;
  fh_rows = (uint8_t)(bottom - top);
#if SPLIT_SCROLL
  split_row0 = fh_top;
  split_rows = fh_rows;
#endif
  room_new = 1;
  comp_changed = 1;
  vm_update_bg();
  vm_update_actors();
}
#endif

#ifdef SCUMM_V3
static uint8_t fx_in, fx_out, fx_new;  /* oldRoomEffect: what the scripts set (it stays, as in ScummVM), and the one latched at the room change */
#ifndef V3_FONTS
extern uint8_t d_row;                  /* script_v3_text.c */
#endif
#if !defined(GAME_INDY3) || defined(V3_FONTS)
static uint8_t v3_ov_active;           /* script_v3_text.c has text or boxes on show */
#endif
/* oldRoomEffect: the low byte is the effect the next picture comes in with,
 * the high byte the one the old picture goes out with (ScummVM's
 * _switchRoomEffect and _switchRoomEffect2); zero asks for a cut. They stay
 * set for every later room change until a script sets others; the in-effect
 * is taken when the old room goes out (ScummVM's _newEffect). */
void gfx_room_effect(uint16_t a)
{
  fx_in = (uint8_t)a;
  fx_out = (uint8_t)(a >> 8);
}

void gfx_overlay_dirty(uint8_t what, uint8_t on)
{
#ifdef V3_FONTS
  if (what == 1) v3_text_wipe();
  txt_new[0] = txt_new[1] = 1;
#endif
  v3_ov_active = on ? (v3_ov_active | what) : (v3_ov_active & ~what);
  /* Speech is drawn on top at each update: only the rows of the picture
   * that earlier speech lay on are copied again (Indy's lies above it). */
  if (what != 1) {
    comp_changed = 1;
  }
  else {
    band_dirty();
    band_r1 = 0;
  }
  vm_update_bg();
}
#else
#define v3_ov_active 0
#endif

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
#ifdef V3_FONTS
  char text[OV_LEN + 1];                /* (ov_text is in this bank) */
  memcpy(text, ov_text[i], sizeof text);
  v3_font_line(scr, ov_x[i], ov_y[i], text, ov_col[i]);
#else
  text_draw(scr, ov_x[i], TROW(ov_y[i]), ov_text[i], ov_col[i], 0);
#endif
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
  uint8_t i, ky, first = TEXT_COLS, end = 0;
  if (y >= 2 && y < 18) {
    overlay_put(x, y, s, n, colour);    /* in the play area */
    return;
  }
#if defined(GAME_INDY3) && !defined(V3_FONTS)
  if (y >= 18 && v3_speech_low) {       /* the verbs are back: the speech */
    v3_speech_low = 0;                  /* goes over the picture again    */
    video_fill_rect(SCR_A, 0, 144, 320, 56, 0);
    video_fill_rect(SCR_B, 0, 144, 320, 56, 0);
    v3_ov_active |= 1;
    vm_update_bg();
  }
#endif
  ky = KEPT(y);
  for (i = 0; i < n && x < TEXT_COLS; ++i, ++x) {
    if (text_chr[ky][x] != (uint8_t)s[i] || text_col[ky][x] != colour) {
      text_chr[ky][x] = (uint8_t)s[i];
      text_col[ky][x] = colour;
      if (first == TEXT_COLS) first = x;
      end = (uint8_t)(x + 1);
    }
  }
  /* Both screens already hold the unchanged cells. Keep one bounding
   * span so small gaps don't add extra banked text_draw calls. */
  if (end) redraw_cells(first, y, (uint8_t)(end - first));
}

void gfx_clear_dialog(void)
{
  clear_rows(0, 2);
}

void gfx_print_dialog(uint8_t color, const char *text, uint8_t num_chars)
{
  uint8_t i, n, start = 0, row = 0;
  char lines[2][TEXT_COLS];
  memset(lines, ' ', sizeof lines);
  /* Build the final two rows before touching either screen. Preserve the
   * existing wrap/newline rules, including overwrites of the second row. */
  for (i = 0; i < num_chars; ++i) {
    if (text[i] == 1 || (i - start == TEXT_COLS && row == 0)) {
      n = (uint8_t)(i - start);
      if (n > TEXT_COLS) n = TEXT_COLS;
      memcpy(lines[row], text + start, n);
      row = 1;
      start = text[i] == 1 ? (uint8_t)(i + 1) : i;
    }
  }
  n = (uint8_t)(num_chars - start);
  if (n > TEXT_COLS) n = TEXT_COLS;
  memcpy(lines[row], text + start, n);
  for (row = 0; row < 2; ++row) {
    for (i = 0; i < TEXT_COLS && lines[row][i] == ' '; ++i) {
    }
    if (i < TEXT_COLS) {
      put_text(0, row, lines[row], TEXT_COLS, color);
    }
    else {
      /* Empty rows must be cleared across the virtual screen, not just
       * its visible window, so later scrolling cannot expose old text. */
      for (i = 0; i < TEXT_COLS && text_chr[row][i] == ' '; ++i) {
      }
      if (i < TEXT_COLS) clear_rows(row, 1);
    }
  }
}

#ifdef GAME_MM
/* Maniac Mansion's engine names text styles instead of colours. */
static uint8_t style_colour(uint8_t style)
{
#ifdef SCUMM_V3
  if (style & 0x80) return style & 0x0f;   /* script-selected verb colour */
#endif
  switch (style) {
    case TEXT_STYLE_HIGHLIGHTED:     return 0x0e;
    case TEXT_STYLE_DIM:             return 0x08;
    case TEXT_STYLE_SENTENCE:
    case TEXT_STYLE_INVENTORY:       return 0x0d;
    case TEXT_STYLE_INVENTORY_ARROW: return 0x01;
    default:                         return 0x02;
  }
}
#define TEXT_COLOUR_PARAM uint8_t style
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

#ifndef V3_FONTS                       /* (else: v3_verb_print) */
void gfx_change_interface_text_style(uint8_t x, uint8_t y, uint8_t size, TEXT_COLOUR_PARAM)
{
  uint8_t i, ky, first = TEXT_COLS, end = 0;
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
  ky = KEPT(y);
  for (i = 0; i < size && x + i < TEXT_COLS; ++i) {
    if (text_col[ky][x + i] != colour) {
      text_col[ky][x + i] = colour;
      if (first == TEXT_COLS) first = (uint8_t)(x + i);
      end = (uint8_t)(x + i + 1);
    }
  }
  if (end) redraw_cells(first, y, (uint8_t)(end - first));
}
#endif

void gfx_clear_sentence(void)
{
  clear_rows(18, 1);
}

void gfx_clear_verbs(void)
{
#ifdef SCUMM_V4
  clear_rows(18, 7);        /* the sentence (a verb) to the inventory's end */
#else
  clear_rows(19, 3);
#endif
  if (ov_n) {                           /* verbs in the play area go too */
    ov_n = 0;
    comp_changed = 1;
  }
}

#ifdef V3_FONTS
/* the verbs in the picture (each is put again if it is still there) */
void gfx_clear_overlays(void)
{
  if (ov_n) {
    ov_n = 0;
    comp_changed = 1;
  }
}
#endif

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
  for (i = 0; i < SCREEN_BLOCKS - 1; ++i) {
    mmu_fill_block(SCR_A + i, 0x00);
    mmu_fill_block(SCR_B + i, 0x00);
  }
  /* the last 8 rows: the rest of those blocks holds the view mask and
   * resource cache pages (diskio_coco.c) */
  video_fill_rect(SCR_A, 0, 192, 320, 8, 0);
  video_fill_rect(SCR_B, 0, 192, 320, 8, 0);
  cur_shown = 0;
  scr_xoff_a = scr_xoff_b = 0;
  room_new = 1;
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
  room_new = 1;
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
    uint8_t *p = room +
#ifdef SCUMM_V3_FH_LIVE
      29
#else
      28
#endif
      + 2 * (uint16_t)n + 2 * (uint16_t)i;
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
#ifdef SCUMM_V3_FH_LIVE
  (void)src;
  if (!v3_renderer_room_slot(&v3_live_renderer,room_res_slot))
    fatal_error(ERR_SECTOR_DATA_CORRUPT);
  room_strip_count=(uint8_t)(width / 8);
  room_new=1;
  reset_objects();
#else
#ifndef SCUMM_V3
  v2_objcache_flush();           /* (the images are this room's) */
#endif
  room_block = BLK_ROOM_BITMAP;
  room_strips = ROOM_MAX_STRIPS;
  room_strip_count = (uint8_t)(width / 8);
  room_new = 1;
  uint8_t frame = jiffies;
  room_decode_begin(HEAP_BLOCK(src), HEAP_OFF(src), 0, 0, width, ROOM_ROWS);
  while (room_decode_step(4)) {        /* one 8-pixel strip per slice */
    if (jiffies != frame) {
      frame = jiffies;
      gfx_cursor_refresh();
    }
  }
  reset_objects();
#endif
}

void gfx_decode_masking_buffer(uint16_t bg_masking_offset, uint16_t width)
{
#ifdef SCUMM_V3_FH_LIVE
  (void)bg_masking_offset; (void)width;
#else
  uint16_t at = (uint16_t)res_get_huge_ptr(room_res_slot) + bg_masking_offset;
  uint8_t frame = jiffies;
  room_decode_mask_begin(HEAP_BLOCK(at), HEAP_OFF(at), (uint8_t)(width / 8));
  while (room_decode_mask_step(2)) {    /* at most 254 mask bytes per slice */
    if (jiffies != frame) {
      frame = jiffies;
      gfx_cursor_refresh();
    }
  }
#endif
}

void gfx_set_object_image(uint8_t __huge *src, uint8_t width, uint8_t height)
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

/* ---- the composite: a ring of strips ------------------------------------
 * The composite holds 48 strips (3 blocks); view strip s is composite strip
 * (comp_left + s) mod 48, so a scroll copies in only the strips coming into
 * view instead of all 40. comp_restore and room_decode (room_ring,
 * room_rot) map view strips to it. An object drawn the same way as last
 * time is not decoded again, unless something under it was redrawn. */
#define COMP_RING 48
extern uint8_t comp_rot;              /* actor_asm.asm */
extern uint8_t room_ring, room_rot;   /* room_asm.asm */
static uint8_t comp_valid;            /* the ring holds comp_left's view */
static uint8_t comp_left;
static uint8_t comp_lit;
static uint8_t redraw_hard;           /* this redraw rebuilt everything */
uint8_t gfx_mask_epoch;               /* changes when the view mask may have */
/* Changes when unmasked actor canvases are stale too: a new room, or new
 * colours. A background object redrawn leaves those as they are. */
static uint8_t canvas_epoch;
/* Rectangles of the composite redrawn in this redraw (view strips, rows):
 * an unchanged object over one of them is decoded again. */
#define TOUCH_MAX 6
static uint8_t t_n, t_over;
extern uint8_t t_s0[TOUCH_MAX], t_s1[TOUCH_MAX], t_r0[TOUCH_MAX], t_r1[TOUCH_MAX];  /* cursor_asm.asm */

static void touch(uint8_t s0, uint8_t s1, uint8_t r0, uint8_t r1)
{
  uint8_t i;
  if (t_over) return;                  /* every object already needs decoding */
  /* Keep exact coverage; arbitrary bounding boxes would decode objects
   * in unchanged gaps. No consumption cursor is needed within a redraw. */
  for (i = 0; i < t_n; ++i) {
    if (t_s0[i] == s0 && t_s1[i] == s1 &&
        r0 <= t_r1[i] && r1 >= t_r0[i]) {
      if (r0 < t_r0[i]) t_r0[i] = r0;
      if (r1 > t_r1[i]) t_r1[i] = r1;
      return;
    }
    if (t_r0[i] == r0 && t_r1[i] == r1 &&
        s0 <= t_s1[i] && s1 >= t_s0[i]) {
      if (s0 < t_s0[i]) t_s0[i] = s0;
      if (s1 > t_s1[i]) t_s1[i] = s1;
      return;
    }
  }
  if (t_n == TOUCH_MAX) {
    t_over = 1;
    return;
  }
  t_s0[t_n] = s0; t_s1[t_n] = s1; t_r0[t_n] = r0; t_r1[t_n] = r1;
  ++t_n;
}

static uint8_t touched(int16_t s0, int16_t s1, uint8_t r0, uint8_t r1)
{
  uint8_t i;
  if (t_over) {
    return 1;
  }
  for (i = 0; i < t_n; ++i) {
    /* (cmoc compares an int with a byte unsigned; s0 is below 0 left of the view) */
    if (s0 < (int16_t)t_s1[i] && s1 > (int16_t)t_s0[i] && r0 < t_r1[i] && r1 > t_r0[i]) {
      return 1;
    }
  }
  return 0;
}

#ifndef SCUMM_V3_FH_LIVE
/* Fill view strips v0..v0+n-1 of the composite from the room (or clear
 * them, unlit), in at most two runs around the ring. */
static void comp_fill(uint8_t v0, uint8_t n)
{
  while (n) {
    /* rot < 48 and view strips < 40: at most one wrap, no division. */
    uint8_t slot = (uint8_t)(comp_rot + v0);
    uint8_t k;
    if (slot >= COMP_RING) slot -= COMP_RING;
    k = (uint8_t)(COMP_RING - slot);
    if (k > n) {
      k = n;
    }
    if (comp_lit) {
      room_copy_strips(BLK_ROOM_BITMAP, (uint8_t)(view_left + v0), COMP, slot, k);
    }
    else {
      room_clear_strips(COMP, slot, k);
    }
    v0 += k;
    n -= k;
  }
}

#ifdef SCUMM_V3
/* Decode an object into the composite at view strip screen_x; returns the
 * offset after its picture (where its mask starts). */
static uint16_t comp_object(uint16_t src, int8_t screen_x, uint8_t y, uint8_t w, uint8_t h)
{
  uint16_t end;
  room_block = COMP;
  room_strips = VIEW_STRIPS;
  room_ring = COMP_RING;
  room_rot = comp_rot;
  end = room_decode(HEAP_BLOCK(src), HEAP_OFF(src), screen_x, (uint8_t)(y * 8),
                    (uint16_t)w * 8, (uint8_t)(h * 8));
  room_ring = 0;
  room_block = BLK_ROOM_BITMAP;
  room_strips = ROOM_MAX_STRIPS;
  return end;
}
#else
#define comp_object v2_comp_object    /* (v2_objcache.c: bank 3 is full) */
#endif

#endif

#ifdef V3_PARTIAL
#define VIEW_SLIDE
#include "v3_fullheight_map.h"
void fastcopy(void *dst, const void *src, uint16_t n);
/* The view moved a little: what is known of its strips, and their depth
 * masks (which are kept by column), move along; those that came into view
 * count as changed (was_bot 255), and are composed as any changed strip. */
static void view_slide(int8_t d)
{
  uint8_t i = d > 0 ? 0 : VIEW_STRIPS - 1, j, n = VIEW_STRIPS;
  uint8_t saved = MAP_MMU(SLOT_DATA1) & 0x3F;
  MAP_MMU(SLOT_DATA1) = V3_FH_VIEW_MASK;
  do {
    j = (uint8_t)(i + d);
    if (j < VIEW_STRIPS) {
      strip_was[i] = strip_was[j];
      was_top[i] = was_top[j];
      was_bot[i] = was_bot[j];
      fastcopy((uint8_t *)0xa000 + (uint16_t)i * 200, (uint8_t *)0xa000 + (uint16_t)j * 200, 200);
    }
    else {
      was_top[i] = 0;
      was_bot[i] = 255;
    }
    if (d > 0) ++i; else --i;
  } while (--n);
  MAP_MMU(SLOT_DATA1) = saved;
  ++gfx_mask_epoch; ++canvas_epoch;
}
#endif

void gfx_draw_bg(uint8_t lights)
{
#ifdef SCUMM_V3_FH_LIVE
  uint8_t status, frame=jiffies;
#ifdef VIEW_SLIDE
  int16_t d;
#endif
  uint8_t left=camera_x<20 ? 0 : (uint8_t)(camera_x-20);
  (void)lights;
  if (!room_strip_count) return;
  if (left>room_strip_count-40) left=(uint8_t)(room_strip_count-40);
  if (room_new || left<win_left || left>win_left+SCROLL_MAX) {
    int16_t w=(int16_t)left-SCROLL_MAX/2;
    if (w<0) w=0;
    win_left=(uint8_t)w;
    comp_changed=1;
  }
  view_left=left;
  view_off=(uint8_t)(left-win_left);
#ifdef V3_PARTIAL
  memset(strip_sig,0,sizeof strip_sig);
  memset(strip_bot,0,sizeof strip_bot);
  num_objects_drawn=0;
#ifndef VIEW_SLIDE
  collecting=(uint8_t)(!room_new && v3_live_renderer.ready &&
                       v3_live_renderer.composed_left==left);
  if (collecting) return;       /* (gfx_objects_done does the rest) */
#else
  d=(int16_t)left-(int16_t)v3_live_renderer.composed_left;
  collecting=(uint8_t)(!room_new && v3_live_renderer.ready && d>-20 && d<20);
  if (collecting) {             /* (gfx_objects_done does the rest) */
    if (!d) return;
    v3_live_renderer.part=2;
  }
#endif
#endif
  v3_renderer_view(&v3_live_renderer,left);
  do {
    status=v3_renderer_workspace_step(&v3_live_renderer,256);
    if (jiffies!=frame) { frame=jiffies; gfx_cursor_refresh(); }
  } while (status==1);
  if (!status) fatal_error(ERR_SECTOR_DATA_CORRUPT);
#ifdef VIEW_SLIDE
  if (collecting) {
    view_slide((int8_t)d);
    return;
  }
#endif
  redraw_open=0;
  room_new=0;
  comp_changed=1;
  ++gfx_mask_epoch; ++canvas_epoch;
  num_objects_drawn=0;
#else
  uint8_t left = (uint8_t)(camera_x - 20);
  uint8_t lit = (uint8_t)((lights || LIGHTS_VALUE() == 12) && room_strip_count);
  uint8_t hard = (uint8_t)(room_new || lit != bg_lit || ov_n || co_over || !room_strip_count);
  int16_t d;
  if (room_strip_count > WIN_STRIPS) {
    if (room_new || left < win_left || left > win_left + SCROLL_MAX) {
      int16_t w = (int16_t)left - SCROLL_MAX / 2;  /* the view in the middle */
      if (w < 0) w = 0;                 /* (first: cmoc compares with a byte's sum unsigned) */
      if (w > room_strip_count - WIN_STRIPS) w = room_strip_count - WIN_STRIPS;
      win_left = (uint8_t)w;
      hard = 1;
    }
  }
  else if (win_left) {
    win_left = 0;
    hard = 1;
  }
  d = (int16_t)left - comp_left;
  view_left = left;
  /* (camera_x is below 20 for a moment as some rooms start: the view is
   * then off the window, and the offset stays in range) */
  view_off = (uint8_t)(left - win_left);
  if (view_off > SCROLL_MAX) {
    view_off = (int8_t)view_off < 0 ? 0 : SCROLL_MAX;
  }
#ifdef POSE_CACHE
  if (room_new) pose_flush();
#endif
  room_new = 0;
  bg_lit = lit;
  /* With the flashlight (lights 12) the composite keeps the lit room: the
   * window shows it and the rest of the play area is cleared on screen. */
  comp_lit = lit;
  t_n = t_over = 0;
  if (hard || !comp_valid || d >= VIEW_STRIPS || d <= -VIEW_STRIPS) {
    comp_rot = left;
    while (comp_rot >= COMP_RING) comp_rot -= COMP_RING;
    comp_fill(0, VIEW_STRIPS);
    t_over = 1;                         /* every object is drawn again */
  }
  else if (d) {
    /* The full-redraw branch above handles |d| >= 40. One correction
     * therefore keeps rot + d in the 48-strip ring, including leftward
     * scrolling, without the runtime's signed modulo operation. */
    int16_t rot = (int16_t)comp_rot + d;
    if (rot < 0) rot += COMP_RING;
    else if (rot >= COMP_RING) rot -= COMP_RING;
    ++gfx_mask_epoch;                   /* (the view mask moved) */
    comp_rot = (uint8_t)rot;
    if (d > 0) {
      comp_fill((uint8_t)(VIEW_STRIPS - d), (uint8_t)d);
      touch((uint8_t)(VIEW_STRIPS - d), VIEW_STRIPS, 0, ROOM_ROWS);
    }
    else {
      comp_fill(0, (uint8_t)-d);
      touch(0, (uint8_t)-d, 0, ROOM_ROWS);
    }
  }
  mask_full = (uint8_t)(hard || !comp_valid || d);
  mask_direct = 0;
  comp_left = left;
  comp_valid = 1;
  if (hard) {
    comp_changed = 1;
    co_n = 0;
    ++gfx_mask_epoch; ++canvas_epoch;
  }
  redraw_hard = hard;
  /* Only po_n entries are read by object matching/restoration. Keep
   * inactive slots untouched and avoid all seven calls for an empty list. */
  po_n = co_n;
  if (po_n) {
    memcpy(po_src, co_src, 2 * po_n);
    memcpy(po_end, co_end, 2 * po_n);
    memcpy(po_x, co_x, po_n);
    memcpy(po_y, co_y, po_n);
    memcpy(po_w, co_w, po_n);
    memcpy(po_h, co_h, po_n);
    memset(po_hit, 0, po_n);
  }
  co_n = 0;
  co_over = 0;
  redraw_open = 1;
  num_objects_drawn = 0;
#endif
}

#ifndef SCUMM_V3_FH_LIVE
/* After a redraw: the last redraw's objects that this one didn't draw the
 * same way have gone or changed. Their places are filled from the room
 * again, with this redraw's objects there drawn over them, and copied to
 * the screens. */
/* Restore one full-height strip span and redraw its objects in order. */
static void restore_object_strips(uint8_t s0, uint8_t s1)
{
  uint8_t j;
  comp_fill(s0, (uint8_t)(s1 - s0));
  for (j = 0; j < co_n; ++j) {
    int16_t c0 = (int16_t)co_x[j] - view_left;
    if (c0 < (int16_t)s1 && c0 + (int16_t)co_w[j] > (int16_t)s0) {
      comp_object(co_src[j], (int8_t)c0, co_y[j], co_w[j], co_h[j]);
    }
  }
  mark_dirty((uint8_t)(view_left + s0), (uint8_t)(s1 - s0), 0, ROOM_ROWS);
  ++gfx_mask_epoch;
}

static void redraw_close(void)
{
  uint8_t i, j, pending = 0, p0 = 0, p1 = 0;
  redraw_open = 0;
  if (redraw_hard) {
    return;                             /* (all of it was redrawn) */
  }
  for (i = 0; i < po_n; ++i) {
    if (!po_hit[i]) {
      int16_t s0 = (int16_t)po_x[i] - view_left, s1 = s0 + po_w[i];
      uint8_t r = (uint8_t)(po_y[i] * 8);
      uint8_t merge;
      if (s0 < 0) s0 = 0;
      if (s1 > VIEW_STRIPS) s1 = VIEW_STRIPS;
      if (r >= ROOM_ROWS || s0 >= s1) {
        continue;
      }
      if (co_over) {
        room_new = 1;                   /* (can't redraw what's over it) */
      }
      /* A decode writes the whole object, including outside the span.
       * Merge only consecutive overlapping spans with identical object
       * sets, so the last ordered redraw is exactly the same as before. */
      merge = (uint8_t)(pending && s0 < p1 && s1 > p0);
      if (merge) {
        for (j = 0; j < co_n; ++j) {
          int16_t c0 = (int16_t)co_x[j] - view_left, c1 = c0 + co_w[j];
          if ((c0 < s1 && c1 > s0) != (c0 < (int16_t)p1 && c1 > (int16_t)p0)) {
            merge = 0;
            break;
          }
        }
      }
      if (merge) {
        if (s0 < p0) p0 = (uint8_t)s0;
        if (s1 > p1) p1 = (uint8_t)s1;
      }
      else {
        if (pending) restore_object_strips(p0, p1);
        p0 = (uint8_t)s0;
        p1 = (uint8_t)s1;
        pending = 1;
      }
    }
  }
  if (pending) restore_object_strips(p0, p1);
}

#endif

#ifdef V3_PARTIAL
/* Rows of a strip to the screens: added to the entry before it if that is
 * the strip to its left with the same rows. */
static void dirty_column(uint8_t s, uint8_t r0, uint8_t nr, uint8_t *run)
{
  if (*run != 0xFF && (uint8_t)(dirty_s0[*run] + dirty_ns[*run]) == s &&
      dirty_r0[*run] == r0 && dirty_nr[*run] == nr) {
    ++dirty_ns[*run];
  }
  else if (dirty_count < DIRTY_MAX) {
    *run = dirty_count;
    dirty_s0[dirty_count] = s;
    dirty_ns[dirty_count] = 1;
    dirty_r0[dirty_count] = r0;
    dirty_nr[dirty_count] = nr;
    ++dirty_count;
  }
  else {
    comp_changed = 1;                  /* too many: copy it all */
  }
}

/* A changed strip: the rows its objects cover or covered are put back from
 * the room, and go to the screens. */
static void strip_reset(uint8_t i, uint8_t *run)
{
  uint8_t slot = (uint8_t)((view_left + i) % 48u);
  uint8_t top = strip_top[i], bot = strip_bot[i], y0, y1;
  if (!bot || (was_bot[i] && was_top[i] < top)) top = was_top[i];
  if (was_bot[i] > bot) bot = was_bot[i];
  if (bot > 25) bot = 25;
  y0 = (uint8_t)(top << 3);
  y1 = (uint8_t)(bot << 3);
  if (!v3_view_mask_copy_strip(slot, i) ||
      (y0 < y1 && !v3_composite_copy_strip(slot, slot, y0, y1)))
    fatal_error(ERR_SECTOR_DATA_CORRUPT);
#ifdef V4_PLANE2
  if (v4_two_planes) v3_composite_copy_strip(slot, slot, V4_PLANE2_ROW, 200);
#endif
  if (y1 > ROOM_ROWS) y1 = ROOM_ROWS;
  if (y0 < y1) dirty_column((uint8_t)(view_left + i), y0, (uint8_t)(y1 - y0), run);
}

/* After the objects: 1 to go through them again, drawing. */
uint8_t gfx_objects_done(void)
{
  uint8_t i, run = 0xFF, again = collecting;
  collecting = 0;
  for (i = 0; i < VIEW_STRIPS; ++i) {
    v3_live_renderer.only[i] = 0;
    if (again && (strip_sig[i] != strip_was[i] || was_bot[i] == 255)) {
      strip_reset(i, &run);
      v3_live_renderer.only[i] = 1;
      ++gfx_mask_epoch;
    }
  }
  v3_live_renderer.part = again;       /* draw those strips only */
  if (again) {
    memset(strip_sig, 0, sizeof strip_sig);
    memset(strip_bot, 0, sizeof strip_bot);
  }
  else {
    memcpy(strip_was, strip_sig, sizeof strip_was);
    memcpy(was_top, strip_top, sizeof was_top);
    memcpy(was_bot, strip_bot, sizeof was_bot);
  }
  return again;
}
#endif

#ifndef SCUMM_V3_FH_LIVE
/* The view mask is the room's with each object's in its place. It is kept
 * from one redraw to the next: only strips whose objects changed are copied
 * from the room again and have their objects' masks put back. */

/* An object's mask follows its picture in its data. */
static void mask_apply(uint8_t j)
{
  view_mask_object(HEAP_BLOCK(co_src[j]), co_end[j], (uint8_t)(co_x[j] - view_left),
                   (uint8_t)(co_y[j] * 8), co_w[j], (uint8_t)(co_h[j] * 8));
}

/* The object's strips in the view: 1 if one is marked (mark 0), or if one
 * was not before being marked now (mark 1). */
static uint8_t mask_span(uint8_t x, uint8_t w, uint8_t mark)
{
  int16_t s = (int16_t)x - view_left, e = s + w;
  uint8_t found = 0;
  if (s < 0) s = 0;
  if (e > VIEW_STRIPS) e = VIEW_STRIPS;
  for (; s < e; ++s) {
    if (mark) {
      if (!mask_strip[s]) found = 1;
      mask_strip[s] = 1;
    }
    else if (mask_strip[s]) {
      return 1;
    }
  }
  return found;
}

/* After the objects. */
void gfx_mask_done(void)
{
  uint8_t i, j, k, s, e;
  if (!room_strip_count || mask_direct) {
    return;
  }
  memset(mask_strip, mask_full, sizeof mask_strip);
  if (!mask_full) {
    /* the strips of objects gone, and of ones new or out of order */
    k = 0;
    for (i = 0; i < po_n; ++i) {
      for (j = k; j < co_n; ++j) {
        if (co_src[j] == po_src[i] && co_x[j] == po_x[i] && co_y[j] == po_y[i] &&
            co_w[j] == po_w[i] && co_h[j] == po_h[i]) {
          break;
        }
      }
      if (j < co_n) {
        for (; k < j; ++k) mask_span(co_x[k], co_w[k], 1);
        ++k;
      }
      else {
        mask_span(po_x[i], po_w[i], 1);
      }
    }
    for (; k < co_n; ++k) mask_span(co_x[k], co_w[k], 1);
    /* a mask is put back whole, so all its strips are renewed */
    do {
      s = 0;
      for (j = 0; j < co_n; ++j) {
        if (mask_span(co_x[j], co_w[j], 0)) {
          s |= mask_span(co_x[j], co_w[j], 1);
        }
      }
    } while (s);
  }
  for (s = 0; s < VIEW_STRIPS; s = e + 1) {
    for (e = s; e < VIEW_STRIPS && mask_strip[e]; ++e) {
    }
    if (e > s) {
      view_mask_copy(view_left, s, (uint8_t)(e - s));
    }
  }
  for (j = 0; j < co_n; ++j) {
    if (mask_span(co_x[j], co_w[j], 0)) {
      mask_apply(j);
    }
  }
}
#endif

void gfx_draw_object(uint8_t local_id, uint8_t x, uint8_t y, int8_t screen_x)
{
#ifdef SCUMM_V3_FH_LIVE
  /* (res_get_huge_ptr, without the call into the resources' bank) */
  uint16_t room_base=RESOURCE_BASE+(uint16_t)room_res_slot*256;
#ifdef V3_PARTIAL
  uint8_t i, n;
  uint16_t *sig, key;
#endif
  (void)screen_x;
  if (local_id>=next_obj_slot || !obj_w[local_id] || !obj_h[local_id]) return;
#ifdef V3_PARTIAL
  key=((uint16_t)y<<8)|x;
  i=(uint8_t)(x-view_left);              /* (left of the view wraps round) */
  sig=strip_sig;
  for (n=obj_w[local_id];n;--n,++i) {
    if (i<VIEW_STRIPS) {
      sig[i]=(uint16_t)((sig[i]<<5)-sig[i]+key)*31u+local_id+1;
      if (!strip_bot[i] || y<strip_top[i]) strip_top[i]=y;
      if ((uint8_t)(y+obj_h[local_id])>strip_bot[i]) strip_bot[i]=(uint8_t)(y+obj_h[local_id]);
    }
  }
  if (collecting) return;
#endif
  if (!v3_renderer_workspace_object(&v3_live_renderer,
       obj_src[local_id]-room_base,x,(int16_t)y*8,(uint16_t)obj_w[local_id]*8,
       (uint8_t)(obj_h[local_id]*8),255,1,0)) fatal_error(ERR_SECTOR_DATA_CORRUPT);
  ++num_objects_drawn;
#else
  uint16_t src, end;
  uint8_t w, h, i, s0, ns, r0, nr, same = 0, prev = 0xFF;
  uint8_t ax;
  if (local_id >= next_obj_slot || !obj_w[local_id] || !obj_h[local_id]) {
    return;
  }
  if (screen_x >= VIEW_STRIPS || screen_x + (int8_t)obj_w[local_id] <= 0 || (uint8_t)y >= 16) {
    return;
  }
  src = obj_src[local_id];
  w = obj_w[local_id];
  h = obj_h[local_id];
  ax = (uint8_t)(view_left + screen_x);   /* its room strip */
  for (i = 0; i < po_n; ++i) {            /* drawn the same way last time? */
    /* Already matched entries cannot be reused again this redraw. */
    if (!po_hit[i] && po_src[i] == src && po_x[i] == ax && po_y[i] == (uint8_t)y &&
        po_w[i] == w && po_h[i] == h) {
      po_hit[i] = 1;
      same = 1;
      prev = i;
      break;
    }
  }
  if (same && !touched(screen_x, screen_x + w, (uint8_t)(y * 8), (uint8_t)(y * 8 + h * 8))) {
    end = po_end[prev];                   /* the composite still has it */
  }
  else {
    end = comp_object(src, screen_x, (uint8_t)y, w, h);
  }
  if (co_n >= TRACK_MAX && !mask_direct) {
    mask_full = 1;                /* too many to keep: mask them as they come */
    gfx_mask_done();
    mask_direct = 1;
  }
  if (co_n < TRACK_MAX) {
    co_src[co_n] = src;
    co_end[co_n] = end;
    co_x[co_n] = ax;
    co_y[co_n] = (uint8_t)y;
    co_w[co_n] = w;
    co_h[co_n] = h;
    ++co_n;
    if (mask_direct) {
      mask_apply((uint8_t)(co_n - 1));
    }
  }
  else {
    co_over = 1;                          /* (the next redraw redraws all) */
    view_mask_object(HEAP_BLOCK(src), end, (uint8_t)screen_x, (uint8_t)(y * 8), w, (uint8_t)(h * 8));
  }
  /* only its rectangle needs copying, unless the screens have it */
  if (!same && clip_rect((int16_t)screen_x * 8, (int16_t)y * 8, (uint8_t)(w * 8),
                         (uint8_t)(h * 8), &s0, &ns, &r0, &nr)) {
    mark_dirty((uint8_t)(s0 + view_left), ns, r0, nr);
    touch(s0, (uint8_t)(s0 + ns), r0, (uint8_t)(r0 + nr));
    ++gfx_mask_epoch;
  }
  ++num_objects_drawn;
#endif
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
  if (y2 > (int16_t)ROOM_ROWS) y2 = ROOM_ROWS;
  if (x >= x2 || y >= y2) {
    return 0;
  }
  *s0 = (uint8_t)(x >> 3);
  *ns = (uint8_t)(((x2 + 7) >> 3) - *s0);
  *r0 = (uint8_t)y;
  *nr = (uint8_t)(y2 - y);
  return 1;
}

#ifdef SCUMM_V3_FH_LIVE
static void fh_comp_restore(uint8_t first, uint8_t count, uint8_t row,
                            uint8_t rows, uint8_t screen)
{
  uint8_t xoff=screen==SCR_A ? scr_xoff_a : scr_xoff_b;
#ifdef SCUMM_V4
  if (!room_strip_count) {              /* (no room: black, for text to lie on) */
    video_fill_rect(screen, 0, fh_top, 320, fh_rows, 0);
    return;
  }
#endif
  if (!v3_renderer_restore(&v3_live_renderer,first,count,row,
                           (uint8_t)(fh_top+row),rows,screen,xoff))
    fatal_error(ERR_SECTOR_DATA_CORRUPT);
}
#define comp_restore fh_comp_restore
#endif

/* ---- fades -------------------------------------------------------------
 * MEGASPUTM's fades close and open a box over the play area in 20 steps,
 * one a frame: 8-pixel rows and 8-pixel columns, rows stopping at the
 * middle 7 steps in. Fading out blanks each ring of the shown screen
 * (its play area is in its first three blocks, mapped at slots 4-6);
 * fading in copies each ring of the new room from the composite with
 * comp_restore, and the update then flips to the full picture. */

static uint8_t fade_pending;

static void ring_clear(uint8_t dst, uint8_t r, uint8_t c)
{
  uint16_t y0 = ROOM_SCREEN_ROW + r * 8, y1 = ROOM_SCREEN_ROW + (15 - r) * 8;
  uint16_t x = (uint16_t)c * 8, w = 320 - 16 * (uint16_t)c;
  video_fill_rect(dst, x, y0, w, 8, 0);
  video_fill_rect(dst, x, y1, w, 8, 0);
  if (y1 > y0 + 8) {
    video_fill_rect(dst, x, y0 + 8, 8, y1 - y0 - 8, 0);
    video_fill_rect(dst, 312 - x, y0 + 8, 8, y1 - y0 - 8, 0);
  }
}

static void show_screen(uint8_t screen_block);

/* in: 1 to open onto the composite, 0 to close to black. */
static void fade(uint8_t in)
{
#ifdef SCUMM_V3_FH_LIVE
  /* v3: a cut, unless a script asked for an effect (oldRoomEffect): the old
   * picture goes out and the new one comes in with it, on the screen being shown. */
  uint8_t dst = front ? SCR_B : SCR_A;
  while (flip_pending) { }
  gfx_cursor_hide();
  if (!in) {
    v3_fx_run(fx_out, 0, dst, fh_top, fh_rows);
    video_fill_rect(dst,0,fh_top,320,fh_rows,0);   /* (the effect on the way in does the rest) */
    fx_new = fx_in;
  }
  else {
    v3_fx_run(fx_new, 1, dst, fh_top, fh_rows);
  }
  needs_full[0]=needs_full[1]=1;
#else
  uint8_t saved[MAP_DS_SAVE_SIZE];
  uint8_t dst;
  uint8_t r, c, step;
  while (flip_pending) {               /* draw on what is really shown */
  }
  dst = front ? SCR_B : SCR_A;
  gfx_cursor_hide();
  if (in) {
    uint8_t x = (uint8_t)(view_off * 4);
    uint8_t cur_x = front ? scr_xoff_b : scr_xoff_a;
    screen_clear(0, ROOM_ROWS, dst);
    if (x != cur_x) {
#if !SPLIT_SCROLL
      text_follow(dst, cur_x, x);
#endif
      if (front) scr_xoff_b = x; else scr_xoff_a = x;
      show_screen(dst);
      platform_wait_vsync();
    }
  }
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
      ring_clear(dst, r, c);
    }
    platform_wait_vsync();
  }
  map_restore_ds(saved);
  needs_full[0] = needs_full[1] = 1;
#endif
}

/* The switch happens in the vsync interrupt (engine_coco.c), so the
 * game carries on meanwhile; the next update waits for it if need be. */
static void show_screen(uint8_t screen_block)
{
  gfx_cursor_hide();                  /* it is on the screen going away */
  flip_addr8 = (uint16_t)(((uint16_t)screen_block << 10));   /* (block * 8192) / 8 */
  flip_hoff = (uint8_t)(0x80 | ((screen_block == SCR_A ? scr_xoff_a : scr_xoff_b) >> 1));
  flip_pending = 1;
}
/* What an update copies to the screen it draws (view strips, rows): an
 * actor already there, unchanged, is put again only if it overlaps one. */
#define DMG_MAX 12
extern uint8_t dm_s0[DMG_MAX], dm_s1[DMG_MAX], dm_r0[DMG_MAX], dm_r1[DMG_MAX];  /* cursor_asm.asm */
static uint8_t dm_n, dm_over;
extern uint8_t act_ver[MAX_DRAWN];     /* a canvas's version (cursor_asm.asm) */
extern uint8_t shown_ver[2 * MAX_DRAWN];

static void damage(uint8_t s0, uint8_t ns, uint8_t r0, uint8_t nr)
{
  uint8_t i, s1 = (uint8_t)(s0 + ns), r1 = (uint8_t)(r0 + nr);
  if (dm_over) return;                 /* all actors already need drawing */
  /* Merge only rectangular unions: coverage for later actors is exact. */
  for (i = 0; i < dm_n; ++i) {
    if (dm_s0[i] == s0 && dm_s1[i] == s1 &&
        r0 <= dm_r1[i] && r1 >= dm_r0[i]) {
      if (r0 < dm_r0[i]) dm_r0[i] = r0;
      if (r1 > dm_r1[i]) dm_r1[i] = r1;
      return;
    }
    if (dm_r0[i] == r0 && dm_r1[i] == r1 &&
        s0 <= dm_s1[i] && s1 >= dm_s0[i]) {
      if (s0 < dm_s0[i]) dm_s0[i] = s0;
      if (s1 > dm_s1[i]) dm_s1[i] = s1;
      return;
    }
  }
  if (dm_n == DMG_MAX) {
    dm_over = 1;
    return;
  }
  dm_s0[dm_n] = s0; dm_s1[dm_n] = s1;
  dm_r0[dm_n] = r0; dm_r1[dm_n] = r1;
  ++dm_n;
}

static uint8_t damaged(uint8_t s0, uint8_t ns, uint8_t r0, uint8_t nr)
{
  uint8_t i, s1 = (uint8_t)(s0 + ns), r1 = (uint8_t)(r0 + nr);
  if (dm_over) {
    return 1;
  }
  for (i = 0; i < dm_n; ++i) {
    if (s0 < dm_s1[i] && s1 > dm_s0[i] && r0 < dm_r1[i] && r1 > dm_r0[i]) {
      return 1;
    }
  }
  return 0;
}

/* A changed rectangle (room strips) copied to a screen, where it shows. */
static void restore_room_rect(uint8_t s0, uint8_t ns, uint8_t r0, uint8_t nr, uint8_t scr)
{
  int16_t s = (int16_t)s0 - view_left, e = s + ns;
  if (s < 0) s = 0;
  if (e > VIEW_STRIPS) e = VIEW_STRIPS;
  if (s < e) {
    comp_restore((uint8_t)s, (uint8_t)(e - s), r0, nr, scr);
    damage((uint8_t)s, (uint8_t)(e - s), r0, nr);
  }
}

/* Actor i is on screen b just as it is now (place, size, canvas). */
static uint8_t actor_kept(uint8_t b, uint8_t i)
{
  /* Changed canvas versions cannot be retained, regardless of position. */
  return i < shown_n[b] && i < act_n &&
         shown_ver[b * MAX_DRAWN + i] == act_ver[i] &&
         shown_x[b][i] == act_x[i] + (int16_t)view_left * 8 &&
         shown_y[b][i] == act_y[i] && shown_w[b][i] == ACT_PIXELS(i) && shown_h[b][i] == act_h[i];
}

#ifdef HAS_PICVERBS
static uint8_t pic_on;           /* picture verbs are on rows 18-23 */
uint8_t gfx_picture_screen(uint8_t b, uint8_t show)
{
  gfx_cursor_hide();
  pic_on = show;
  return b ? scr_xoff_b : scr_xoff_a;
}
#endif

/* Move a screen's text rows to its new horizontal offset; rows with no
 * text are blank all along (clear_rows clears whole rows). */
#if !SPLIT_SCROLL
static void text_follow(uint8_t scr, uint8_t from, uint8_t to)
{
  uint8_t r, c;
  for (r = 0; r < TEXT_ROWS; ++r) {
    if (r == 2) {
      r = 18;
    }
    for (c = 0; c < TEXT_COLS && text_chr[KEPT(r)][c] == ' '; ++c) {
    }
    if (c < TEXT_COLS
#ifdef GAME_LOOM
        || (pic_on && r >= 18)
#endif
        ) {
      text_shift(scr, from, to, (uint8_t)(r * 8), 8);
    }
  }
}
#endif

void gfx_update_main_screen(void)
{
  uint8_t i, s0, ns, r0, nr, x;
  uint8_t b = (uint8_t)(front ^ 1);
  uint8_t scr = b ? SCR_B : SCR_A;
  int16_t d;
#ifdef SCUMM_V3_FH_LIVE
  if (!room_strip_count) {
#ifdef SCUMM_V4
    /* Text without a room ("Days pass...", the credits): once more after it
     * has gone, too. */
    static uint8_t text_was;
    x = text_was;
    text_was = v3_ov_active;
    if (!(x | v3_ov_active))
#endif
    return;
  }
#endif
#ifndef SCUMM_V3_FH_LIVE
  if (redraw_open) {
    redraw_close();
  }
#endif
  if (comp_changed) {
    needs_full[0] = needs_full[1] = 1;
    comp_changed = 0;
    dirty_count = dirty_base[0] = dirty_base[1] = 0;
  }
  while (flip_pending) {                /* the last flip happens at vsync */
  }
  x = (uint8_t)(view_off * 4);
  if (x != (b ? scr_xoff_b : scr_xoff_a)) {
#if !SPLIT_SCROLL
    text_follow(scr, b ? scr_xoff_b : scr_xoff_a, x);
#endif
    if (b) scr_xoff_b = x; else scr_xoff_a = x;
  }
  d = (int16_t)view_left - buf_view[b];
  if (d >= VIEW_STRIPS || d <= -VIEW_STRIPS || ((ov_n || (v3_ov_active & 6)) && d)) {
    needs_full[b] = 1;
  }
#ifdef SCUMM_V3
  else if (d) {
    band_dirty();             /* the speech scrolled along with the screen */
  }
#endif
  dm_n = 0;
  dm_over = (uint8_t)(fl_on || needs_full[b]);   /* (a full copy: put them all) */
#ifndef NO_FLASHLIGHT
  if (fl_on) {                          /* darkness, then the lit window */
#ifdef SCUMM_V3_FH_LIVE
    video_fill_rect(scr,0,fh_top,320,fh_rows,0);
#else
    screen_clear(0, ROOM_ROWS, scr);
#endif
    comp_restore(fl_x, fl_w, fl_y, fl_h, scr);
    needs_full[0] = needs_full[1] = 1;  /* (the next normal update redraws all) */
    shown_n[b] = 0;
  }
  else
#endif
  if (needs_full[b]) {
    comp_restore(0, VIEW_STRIPS, 0, ROOM_ROWS, scr);
    needs_full[b] = 0;
    dirty_base[b] = dirty_count;
  }
  if (!dm_over) {
    if (d > 0) {                        /* strips scrolled into view */
      comp_restore((uint8_t)(VIEW_STRIPS - d), (uint8_t)d, 0, ROOM_ROWS, scr);
      damage((uint8_t)(VIEW_STRIPS - d), (uint8_t)d, 0, ROOM_ROWS);
    }
    else if (d < 0) {
      comp_restore(0, (uint8_t)-d, 0, ROOM_ROWS, scr);
      damage(0, (uint8_t)-d, 0, ROOM_ROWS);
    }
    for (i = dirty_base[b]; i < dirty_count; ++i) {
      restore_room_rect(dirty_s0[i], dirty_ns[i], dirty_r0[i], dirty_nr[i], scr);
    }
    dirty_base[b] = dirty_count;
    for (i = 0; i < shown_n[b]; ++i) {
      if (!actor_kept(b, i) &&
          clip_rect(shown_x[b][i] - (int16_t)view_left * 8, shown_y[b][i], shown_w[b][i], shown_h[b][i],
                    &s0, &ns, &r0, &nr)) {
        comp_restore(s0, ns, r0, nr, scr);
        damage(s0, ns, r0, nr);
      }
    }
  }
  buf_view[b] = view_left;
  for (i = 0; i < act_n; ++i) {
    if (clip_rect(act_x[i], act_y[i], ACT_PIXELS(i), act_h[i], &s0, &ns, &r0, &nr)) {
      if (actor_kept(b, i) && !damaged(s0, ns, r0, nr)) {
        continue;                       /* the screen has it: nothing changed */
      }
      damage(s0, ns, r0, nr);
    }
#ifdef SCUMM_V3_FH_LIVE
    USE_CANVAS(i);
    actor_put_fullheight(act_canvas[i], act_w[i], act_h[i], act_x[i], act_y[i],
                         scr,fh_top,fh_rows);
#else
    ACT_DRAW_AS(i);
    actor_put(act_canvas[i], act_w[i], act_h[i], act_x[i], act_y[i], scr);
#endif
    shown_ver[b * MAX_DRAWN + i] = act_ver[i];
    shown_x[b][i] = act_x[i] + (int16_t)view_left * 8;   /* room pixels */
    shown_y[b][i] = act_y[i];
    shown_w[b][i] = ACT_PIXELS(i);
    shown_h[b][i] = act_h[i];
  }
  shown_n[b] = act_n;
  for (i = 0; i < ov_n; ++i) {
    overlay_draw(scr, i);
  }
#ifdef SCUMM_V3
#ifdef V3_FONTS
  /* The text again, if this screen hasn't this text yet or something was
   * drawn where it is (it can go over itself: the letters are opaque). */
  s0 = v3_text_y0 > fh_top ? (uint8_t)(v3_text_y0 - fh_top) : 0;
  r0 = v3_text_y1 > fh_top ? (uint8_t)(v3_text_y1 - fh_top) : 0;
  if (dm_over || txt_new[b] || (r0 > s0 && damaged(0, VIEW_STRIPS, s0, (uint8_t)(r0 - s0)))) {
    v3_text_draw(scr);
    txt_new[b] = 0;
    if (v3_ov_active & 1) band_add(v3_text_y0, v3_text_y1);
  }
#else
  v3_text_draw(scr);
  if ((v3_ov_active & 1)      /* (d_row: one past the speech's last row) */
#ifdef GAME_INDY3
      && !v3_speech_low
#endif
      ) {
    band_add((uint8_t)v3_slot[0].y & 0xF8, (uint8_t)(d_row << 3));
  }
#endif
#endif
  if (fade_pending) {                   /* the iris opens on the new picture */
    fade_pending = 0;
    fade(1);
  }
  show_screen(scr);
  front = b;
  /* Drop the entries both screens have. Waiting for the list to be wholly
   * used up is not enough: with something changing on every update one
   * screen is always behind, and the list filled until everything was
   * copied again. */
  i = dirty_base[0] < dirty_base[1] ? dirty_base[0] : dirty_base[1];
  if (i) {          /* (the four lists as one: the spare ends don't matter) */
    for (x = i; x < 4 * DIRTY_MAX; ++x) dirty[(uint8_t)(x - i)] = dirty[x];
    dirty_count -= i;
    dirty_base[0] -= i;
    dirty_base[1] -= i;
  }
}

/* ---- palettes, flashlight, actors -------------------------------------- */

void gfx_copy_palette(uint8_t dst_palette, uint8_t src_idx, uint8_t dst_idx)
{
  if ((dst_palette & 15) == 14) {      /* the room's colours: the GIME's */
    ++gfx_mask_epoch; ++canvas_epoch;
    platform_room_colour(dst_idx, src_idx);
    return;
  }
  dst_palette &= 15;
  dst_idx &= 15;
  src_idx &= 15;
  if (actor_remap[dst_palette][dst_idx] != src_idx) {
    actor_remap[dst_palette][dst_idx] = src_idx;
#ifdef POSE_CACHE
  pose_flush();
#endif
    ++gfx_mask_epoch; ++canvas_epoch;                  /* palette changed: canvases stale */
  }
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
#ifndef NO_FLASHLIGHT
  /* MEGASPUTM's window: flashlight_width characters by flashlight_height
   * x 8 rows, centred on the cursor and kept inside the play area. */
  uint8_t w = vm_state.flashlight_width, h = (uint8_t)(vm_state.flashlight_height * 8);
  int16_t x = (int16_t)(input_cursor_x >> 3) - (w >> 1);
  int16_t y = (int16_t)input_cursor_y - (ROOM_SCREEN_ROW) - (h >> 1);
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
#endif
}
void gfx_reset_actor_palette(uint8_t palette_idx)
{
  uint8_t i, changed = 0;
  palette_idx &= 15;
  for (i = 0; i < 16; ++i) {
#ifdef SCUMM_V3
    uint8_t colour = 0xFF;            /* not set: the costume's own (actor.c) */
#else
    uint8_t colour = i == 1 ? 0 : i;
#endif
    if (actor_remap[palette_idx][i] != colour) {
      actor_remap[palette_idx][i] = colour;
      changed = 1;
    }
  }
  if (changed) ++gfx_mask_epoch; ++canvas_epoch;
#ifdef POSE_CACHE
  if (changed) pose_flush();
#endif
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
  if (memcmp(actor_remap, src, sizeof actor_remap) != 0) {
    ++gfx_mask_epoch; ++canvas_epoch;                  /* (kept actor canvases are stale) */
    memcpy(actor_remap, src, sizeof actor_remap);
#ifdef POSE_CACHE
    pose_flush();
#endif
  }
}
void gfx_enable_flashlight(void)
{
#ifndef NO_FLASHLIGHT
  fl_on = 1;
#endif
}
void gfx_disable_flashlight(void)
{
#ifndef NO_FLASHLIGHT
  fl_on = 0;
#endif
  comp_changed = 1;
}
void gfx_flashlight_irq_update(uint8_t enable) { (void)enable; }

/* An actor drawn exactly as last frame (same place, size, palette, cels,
 * view mask and colours) keeps last frame's canvas: its cels are held back
 * until gfx_apply_actor_masking, which the CoCo build of actor.c always
 * calls, and drawn only if something differs. */
#define CEL_MAX 16
extern uint16_t ak_canvas[MAX_DRAWN];
extern int16_t  ak_sx[MAX_DRAWN];
#ifdef SCUMM_V3
extern int16_t  ak_sy[MAX_DRAWN];
#else
extern uint8_t  ak_sy[MAX_DRAWN];
#endif
extern uint8_t  ak_w[MAX_DRAWN], ak_h[MAX_DRAWN], ak_pal[MAX_DRAWN];
extern uint8_t  ak_epoch[MAX_DRAWN], ak_mask[MAX_DRAWN], ak_ncel[MAX_DRAWN];
extern uint16_t ak_h1[MAX_DRAWN], ak_h2[MAX_DRAWN];
extern uint16_t ac_ptr[CEL_MAX];
extern uint8_t  ac_x[CEL_MAX], ac_y[CEL_MAX], ac_mir[CEL_MAX];
static uint8_t  ak_n;                  /* actors kept from last frame */

static uint8_t  ac_n, ac_drawn;        /* cels held, cels already drawn */
#ifdef FAR_CELS
static uint16_t ac_page[CEL_MAX];
#endif
static uint16_t ac_h1, ac_h2;
#ifdef SCUMM_V3
static uint8_t ac_scaled;
#endif

#ifdef POSE_CACHE
static uint8_t pose_costume;
void gfx_pose_costume(uint8_t costume) { pose_costume = costume; }
#endif

uint8_t gfx_prepare_actor_drawing(uint8_t rrb_idx, int16_t pos_x, gfx_actor_y_t pos_y,
                                  uint8_t width, uint8_t height, uint8_t palette)
{
  int16_t sx = pos_x - (int16_t)view_left * 8;
#ifdef C64_ACTORS
  uint8_t columns = c64_half ? (uint8_t)((width + 1) >> 1) : width;
#else
#define columns width
#endif
  uint16_t size = (uint16_t)columns * height;
  (void)rrb_idx;
  if (act_n >= MAX_DRAWN) return 0;
  if (!width || !height) return 0;
  if (sx >= 320 || sx + width <= 0) return 0;
  /* Check the top here; the screen renderer clips the bottom. */
  if ((int16_t)pos_y + (int16_t)height <= 0) return 0;
#ifdef SPARE_CANVAS
  if (size > 0x1000u && size <= SPARE_CANVAS_BYTES && spare_for == 0xFF) {
    spare_for = (uint8_t)act_n;
  }
  if (spare_for == act_n) {
    act_canvas[act_n] = SPARE_CANVAS_AT;
  }
  else
#endif
  {
  if (size > CANVAS_BYTES - canvas_next) return 0;
  act_canvas[act_n] = canvas_next;
  }
  act_x[act_n] = sx;
  act_y[act_n] = pos_y;
  act_w[act_n] = columns;
#ifdef C64_ACTORS
  act_px[act_n] = c64_half ? (uint8_t)(columns << 1) : columns;
#endif
  act_h[act_n] = height;
  act_pal[act_n] = palette & 15;
#ifdef SPARE_CANVAS
  if (spare_for != act_n)
#endif
  {
    uint8_t i = (uint8_t)act_n, pages = (uint8_t)((size + 255) >> 8);
    if (pages > ak_room[i]) ak_room[i] = pages;
    /* (not near the end of the work area: every actor must still fit) */
    if (canvas_next + ((uint16_t)ak_room[i] << 8) <= CANVAS_BYTES / 4 * 3) {
      size = (uint16_t)ak_room[i] << 8;
    }
    canvas_next += size;
  }
  ++act_n;
  ac_n = ac_drawn = 0;
#ifdef SCUMM_V3
  ac_scaled = 0;
#endif
  ac_h1 = 0;
#ifdef SPARE_CANVAS
  if (spare_for == act_n - 1) ac_h1 = 0x55;     /* (that offset is no other canvas's) */
#endif
#ifdef POSE_CACHE
  ac_h2 = (uint16_t)(0x5A5A + pose_costume);    /* (its cels may move) */
#else
  ac_h2 = 0x5A5A;
#endif
  return 1;
}

static void cels_draw(uint8_t i, uint8_t from)
{
  uint8_t k;
  USE_CANVAS(i);
  if (from == 0) {
#ifdef SCUMM_V3
    if (!ac_scaled)
#endif
    canvas_clear(act_canvas[i], (uint16_t)act_w[i] * act_h[i]);
  }
  for (k = from; k < ac_n; ++k) {
#ifdef FAR_CELS
    map_ds_resource(ac_page[k]);
#endif
    actor_cel(act_canvas[i], act_h[i], ac_x[k], ac_y[k], (const uint8_t *)ac_ptr[k], ac_mir[k],
              actor_remap[act_pal[i]]);
  }
  ac_drawn = ac_n;
}

void gfx_draw_actor_cel(uint8_t xpos, uint8_t ypos, struct costume_cel *cel_data, uint8_t mirror)
{
  const uint8_t *c = (const uint8_t *)cel_data;
  uint16_t v;
  if (ac_n == CEL_MAX) {                /* (more than can be held: draw now) */
    cels_draw((uint8_t)(act_n - 1), ac_drawn);
    ac_n = ac_drawn = 0;
    ac_h1 ^= 0xFFFF;                    /* (and never matches) */
  }
  ac_ptr[ac_n] = (uint16_t)c;
  ac_x[ac_n] = xpos;
  ac_y[ac_n] = ypos;
  ac_mir[ac_n] = mirror;
#ifdef FAR_CELS
  ac_page[ac_n] = gfx_cel_page;
#endif
  ++ac_n;
  v = (uint16_t)c ^ ((uint16_t)xpos << 8 | ypos) ^ ((uint16_t)c[0] << 8 | c[1]) ^ ((uint16_t)c[2] << 4) ^ mirror;
#ifdef FAR_CELS
  v += gfx_cel_page * 257u;
#endif
  ac_h1 = (uint16_t)((ac_h1 << 3 | ac_h1 >> 13) ^ v);
  ac_h2 = (uint16_t)(ac_h2 + v + (ac_h2 >> 7));
}

#ifdef SCUMM_V3
void gfx_draw_actor_cel_scaled(cel_x_t x, uint8_t y, struct costume_cel *cel,
    uint8_t mirror, uint8_t sx, uint8_t sy, uint8_t px, uint8_t py)
{
  uint8_t i;
  if (sx == 255 && sy == 255
#ifdef CROP_ACTORS
      && !gfx_crop_cels
#endif
      ) {
    gfx_draw_actor_cel((uint8_t)x, y, cel, mirror);
    return;
  }
  i = (uint8_t)(act_n - 1);
  cels_draw(i, ac_drawn);
#ifdef FAR_CELS
  map_ds_resource(gfx_cel_page);
#endif
  actor_scaled_cel(act_canvas[i], act_h[i], act_w[i], x, y, (const uint8_t *)cel,
                   mirror, actor_remap[act_pal[i]], sx, sy, px, py);
  /* The scaled slow path paints immediately. Do not clear this canvas
   * or reuse an unscaled cached canvas when finishing the actor. */
  ac_scaled = 1;
}
#endif

void gfx_apply_actor_masking(int16_t xpos, gfx_actor_y_t ypos, uint8_t masking)
{
  uint8_t i = (uint8_t)(act_n - 1);
  (void)xpos; (void)ypos;
  /* Unmasked pixels depend on cels/palette, not screen position. Masked
   * canvases must still be rebuilt after moving through the room mask. */
  if (
#ifdef SCUMM_V3
      !ac_scaled &&
#endif
      i < ak_n && ac_drawn == 0 && ak_canvas[i] == act_canvas[i] &&
      (!masking || (ak_sx[i] == act_x[i] && ak_sy[i] ==
#ifdef SCUMM_V3
                    act_y[i]
#else
                    (uint8_t)act_y[i]
#endif
                    )) &&
      ak_w[i] == act_w[i] && ak_h[i] == act_h[i] &&
      ak_pal[i] == act_pal[i] && ak_mask[i] == masking &&
      ak_epoch[i] == (masking ? gfx_mask_epoch : canvas_epoch) &&
      ak_ncel[i] == ac_n && ak_h1[i] == ac_h1 && ak_h2[i] == ac_h2) {
    return;                             /* last frame's canvas is this one */
  }
  USE_CANVAS(i);
#ifdef POSE_CACHE
  if (ac_drawn == 0                     /* (nothing painted yet) */
#ifdef SCUMM_V3
      && !ac_scaled
#endif
      ) {
    struct pose_key k;
    k.h1 = ac_h1; k.h2 = ac_h2;
    k.w = act_w[i]; k.h = act_h[i]; k.pal = act_pal[i]; k.costume = pose_costume;
    if (!pose_fetch(&k, act_canvas[i])) {
      cels_draw(i, 0);
      pose_keep(&k, act_canvas[i]);
    }
  }
  else
#endif
  cels_draw(i, ac_drawn);
  ++act_ver[i];                         /* (screens showing it are stale) */
  if (masking) {
#ifdef SCUMM_V3_FH_LIVE
    if (!v3_actor_mask(act_canvas[i], act_w[i], act_h[i], act_x[i], act_y[i]
#ifdef V4_PLANE2
                       , masking >= 2 && v4_two_planes ?
                           (uint8_t)(v3_live_renderer.composed_left % 48u) + 1 : 0
#endif
                       ))
      fatal_error(ERR_SECTOR_DATA_CORRUPT);
#else
    ACT_DRAW_AS(i);
    actor_mask(act_canvas[i], act_w[i], act_h[i], act_x[i], act_y[i]);
#endif
  }
  /* kept for next frame, unless an earlier actor's canvas moved this one */
  if (i <= ak_n) {
    ak_canvas[i] = act_canvas[i];
    ak_sx[i] = act_x[i];
#ifdef SCUMM_V3_FH_LIVE
    ak_sy[i] = act_y[i];
#else
    ak_sy[i] = (uint8_t)act_y[i];
#endif
    ak_w[i] = act_w[i];
    ak_h[i] = act_h[i];
    ak_pal[i] = act_pal[i];
    ak_epoch[i] = masking ? gfx_mask_epoch : canvas_epoch;
    ak_mask[i] = masking;
    ak_ncel[i] = ac_n;
    ak_h1[i] = ac_h1;
    ak_h2[i] = ac_h2;
    if (i == ak_n) {
      ++ak_n;
    }
  }
}

void gfx_finalize_actor_drawing(void) {}

void gfx_reset_actor_drawing(void)
{
  if (act_n < ak_n) {
    ak_n = act_n;                       /* fewer actors: the rest are gone */
    memset(ak_room, 0, sizeof ak_room);
  }
  act_n = 0;
  canvas_next = 0;
#ifdef SPARE_CANVAS
  spare_for = 0xFF;
#endif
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
  help_line(y++, 14, "CoCoSCUM");
  help_line(y++, 15, "MEGASPUTM for the Tandy CoCo 3");
  ++y;
  help_line(y++, 11, "MEGASPUTM by");
  help_line(y++, 15, " Robert Steffens (kibo),");
  help_line(y++, 15, " Daniel England (M3wP)");
  help_line(y++, 11, "Thanks to the ScummVM team");
  ++y;
  help_line(y++, 11, "Keys");
#ifdef SCUMM_V3
  help_line(y++, 15, "F1          Load/save game");
  help_line(y++, 15, "F2          Restart game");
#ifdef GAME_PASS
  help_line(y++, 15, "CTRL        Help      /  This page");
#else
  help_line(y++, 15, "CTRL        This help");
#endif
#else
#ifdef GAME_MM
  help_line(y++, 15, "1 2 3       Select kid");
#endif
  help_line(y++, 15, "F1 or 5     Load/save game");
  help_line(y++, 15, "F2 or 8     Restart game");
#endif
  help_line(y++, 15, "BREAK       Skip cutscene");
  help_line(y++, 15, ", .         Change text rate");
  help_line(y++, 15, "SPACE       Pause game");
  help_line(y++, 15, "ENTER       Execute sentence");
  help_line(y++, 15, "Q-T A-G Z-B Verbs, by row");
  help_line(y++, 15, "U J I O K L Inventory");
  help_line(y++, 15, "Arrows      Move cursor");
  help_line(y++, 15, "CLEAR       Click (left button)");
  help_line(y++, 15, "Mouse (@: joystick): right port");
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
  palette &= 15;
  col_idx &= 15;
  if (actor_remap[palette][col_idx] != r) {
    actor_remap[palette][col_idx] = r;
#ifdef POSE_CACHE
    pose_flush();
#endif
    ++gfx_mask_epoch; ++canvas_epoch;
  }
}
#endif



