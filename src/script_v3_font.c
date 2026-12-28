/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* text in the game's own fonts (V3_FONTS), in place of the 8x8
 * one of script_v3_text.c: letters of their own widths, at any pixel, over
 * the picture with no box, the fonts that have one with a black outline.
 *
 * Speech and the text that stays (print(254)) go over the picture after each
 * update of it (v3_text_draw). Nothing is kept of what is under them: the
 * picture's rows are copied from the composite again when they change
 * (gfx_overlay_dirty). Verbs are below the picture, on black, each drawn when
 * it changes (v3_verb_text).
 *
 * As ScummVM's CHARSET_1 and drawString: a line is broken at a newline code
 * (1) or at the last space before the right edge, and centred on x if asked;
 * one that is centred has as much room as the nearer side has twice.
 */

#ifdef V3_FONTS
#include <stdint.h>
#include <string.h>
#include "vm.h"
#include "map.h"
#include "gfx.h"
#include "actor.h"
#include "platform.h"
#include "memmap.h"
#include "room.h"
#include "v3_picverbs.h"

/* v3_font.asm */
extern uint8_t fnt_height;
extern uint8_t fnt_outlined;              /* the charset's; or set after fnt_select */
extern uint8_t fnt_shadow;                /* the outline only right and below */
void    fnt_select(uint8_t charset);
uint8_t fnt_width(uint8_t c);
uint8_t fnt_draw(uint8_t screen_block, uint16_t x, uint8_t y, uint8_t c, uint8_t colour);

extern uint8_t split_row0, split_rows;     /* sound_firq.asm: the picture */
#define PICTURE_END ((uint8_t)(split_row0 + split_rows))

#ifdef GAME_PASS
#define KEEP_MAX   10                      /* texts that stay (print(254)) */
#elif defined(GAME_INDY3)
#define KEEP_MAX   29                      /*  (a page of its credits has as many, and 440 letters) */
#else
#define KEEP_MAX   20                      /*  (Monkey Island's recipe has 18) */
#endif
#ifdef GAME_PASS
/* the sampler's help pages: up to 520 letters, past the variables in $34
 * (seen at $8000: KEPT_IN and KEPT_OUT round every use) */
#define KEEP_CHARS 700
#define kept_text  ((char *)(0x8000 + V4_NAMES_AT + V4_NAMES_SIZE))
#define KEPT_IN    uint8_t was = (uint8_t)(MAP_MMU(SLOT_DATA0) & 0x3F); MAP_MMU(SLOT_DATA0) = BLK_V4_VARS;
#define KEPT_OUT   MAP_MMU(SLOT_DATA0) = was;
#else
#define KEEP_CHARS 480                     /*  and their letters */
static char      kept_text[KEEP_CHARS];
#define KEPT_IN
#define KEPT_OUT
#endif
static v3_slot_t kept[KEEP_MAX];
static uint8_t   kept_len[KEEP_MAX];
static uint8_t   kept_n;
static uint8_t   box_n;                    /* boxes (drawBox) on show, below */
static uint8_t   low_box;
static uint8_t   low_y0, low_y1;           /* speech is below the picture there */
/* how far a letter's foot (a q's) goes below what the font says its height is */
#ifdef SCUMM_V4
#define OVERHANG 2
#else
#define OVERHANG 0
#endif
static uint8_t   end_y;                    /* one past the last draw_text's */

/* Text and boxes belong to the room they were put in. */
static void room_check(void)
{
  if (v3_text_room != VAR_DIRECT8(VAR_SELECTED_ROOM)) {
    v3_text_room = VAR_DIRECT8(VAR_SELECTED_ROOM);
    kept_n = box_n = low_box = 0;
  }
}

#include "script_v3_box.inc"

static void draw_text(uint8_t scr, const v3_slot_t *p, const char *s, uint8_t n, uint8_t color)
{
  int16_t room, w, before, x;
  uint8_t i, from = 0, end, space, c, y = (uint8_t)p->y;
  fnt_select(p->center >> 4);
#ifdef SCUMM_V4
  room = p->right - p->x - 1;
#else
  /* v3 has one kind of letter, and bits of the colour for its shadow ($80) or,
   * in Loom, an outline ($40). Speech has one whatever its colour (but black,
   * on Henry's diary). Its lines are broken in the text: a longer one than
   * the screen is broken here. */
  fnt_outlined = (color & 0xC0) || (p == v3_slot && (color & 15));
#ifdef GAME_LOOM
  fnt_shadow = (color & 0xC0) == 0x80;
#else
  fnt_shadow = 1;
#endif
  room = p->center & 1 ? 320 : p->right - p->x + 1;
#endif
#ifdef SCUMM_V4
  if (p->center & 1) {
    if (room > p->x) room = p->x;
    room <<= 1;
  }
#endif
  if (room < 16) room = 320;
  while (from < n && y < SCREEN_HEIGHT) {
    w = before = 0;
    space = 0xff;
    for (i = from; i < n && s[i] != 1; ++i) {
      c = (uint8_t)s[i];
      if (c == ' ') {
        space = i;
        before = w;
      }
      w += fnt_width(c);
      if (w > room) break;
    }
    end = i;
    if (i < n) {
      if (s[i] == 1) {
        ++i;
      }
      else if (space != 0xff && space > from) {
        end = space;
        w = before;
        i = (uint8_t)(space + 1);
      }
      else if (i == from) {
        end = ++i;                         /* (a letter a line, at least) */
      }
    }
    x = p->x;
    if (p->center & 1) x -= w >> 1;
    if (x < 1) x = 1;                      /* (room for the outline) */
    for (; from < end; ++from) {
      x += fnt_draw(scr, (uint16_t)x, y, (uint8_t)s[from], color);
    }
    from = i;
#ifndef SCUMM_V4
    if (p->height) y = (uint8_t)(y + p->height);
    else
#endif
    y = (uint8_t)(y + fnt_height);
  }
  end_y = y;
  if ((uint8_t)p->y < v3_text_y0) v3_text_y0 = (uint8_t)p->y;
  y += OVERHANG;
  if (y > v3_text_y1) v3_text_y1 = y;
}

/* The renderer's hook: the text that stays and the speech, on screen scr. */
void v3_text_draw(uint8_t scr)
{
  uint8_t i;
  uint16_t at = 0;
  v3_text_y0 = 255;
  v3_text_y1 = 0;
  room_check();
  if (box_n) {
    boxes_draw(scr);
    v3_text_y0 = 0;                        /* (they may be anywhere) */
    v3_text_y1 = 200;
  }
  {
    KEPT_IN
    for (i = 0; i < kept_n; ++i) {
      draw_text(scr, &kept[i], kept_text + at, kept_len[i], kept[i].color);
      at += kept_len[i];
    }
    KEPT_OUT
  }
  if (print_message_ptr) {
    draw_text(scr, &v3_slot[0], print_message_ptr, print_message_num_chars, message_color);
    if (end_y > PICTURE_END) {
      low_y0 = (uint8_t)v3_slot[0].y;
      if (low_y0 < PICTURE_END) low_y0 = PICTURE_END;
      low_y1 = end_y > SCREEN_HEIGHT - OVERHANG ? SCREEN_HEIGHT : (uint8_t)(end_y + OVERHANG);
    }
  }
}

static void wipe(uint16_t x, uint8_t y, uint16_t w, uint8_t h)
{
  w += (x & 1) + 1;                    /* (it fills pairs of pixels: the odd one too) */
  video_fill_rect(BLK_SCREEN_A, x, y, w, h, 0);
  video_fill_rect(BLK_SCREEN_B, x, y, w, h, 0);
}

/* Speech changes: what of it was outside the picture goes, as nothing else
 * redraws there. */
void v3_text_wipe(void)
{
  if (v3_text_y0 < split_row0) wipe(0, 0, 320, split_row0);     /* above (Indy's) */
  if (low_y1) {
    wipe(0, low_y0, 320, low_y1 - low_y0);
    low_y1 = 0;
  }
}

static void forget(uint8_t i)
{
  uint8_t k;
  uint16_t at = 0;
  KEPT_IN
  for (k = 0; k < i; ++k) at += kept_len[k];
  for (k = kept_len[i]; at + k < KEEP_CHARS; ++at) kept_text[at] = kept_text[at + k];
  KEPT_OUT
  for (--kept_n; i < kept_n; ++i) {
    kept[i] = kept[i + 1];
    kept_len[i] = kept_len[i + 1];
  }
}

#ifdef GAME_PASS
/* An object's picture is drawn (at x, y, w wide in cells, h high): what text
 * starts under it goes (a page of the sampler's help, for the next). */
void v3_text_under(uint8_t x, uint8_t y, uint8_t w, uint8_t h)
{
  uint8_t i, c;
  room_check();
  for (i = 0; i < kept_n; ) {
    c = (uint8_t)(kept[i].x >> 3);
    if ((uint8_t)(c - x) < w && (uint8_t)(kept[i].y - y) < h) forget(i);
    else ++i;
  }
}
#endif

/* Text that stays (print(254, ...)): until the room changes or it is put
 * again at the same place. Below the picture nothing is redrawn: it is drawn
 * on both screens, once, and a drawBox takes it away. */
void v3_text_put(const char *text)
{
  const v3_slot_t *s = v3_slot + 1;
  uint8_t i, n;
  uint16_t at = 0;
#ifdef GAME_INDY3
  if (!text) {                             /* (a new page: script_v3.inc) */
    kept_n = 0;
    gfx_overlay_dirty(2, 1);
    return;
  }
#endif
#ifdef GAME_PASS
  /* (without the spaces before a line's end: the longest page of its help is
   * 258 letters with them) */
  {
    const char *from = text;
    char *to = (char *)text;
    while ((*to = *from++) != 0) {
      if (*to != ' ' || *from != 1) ++to;
    }
  }
#endif
  n = (uint8_t)strlen(text);
  room_check();
  if (s->y >= PICTURE_END) {
#ifdef HAS_PICVERBS
    /* over a verb's picture, perhaps, that is still to be drawn */
    v3_picdraw(PV_DRAW, 0, (ui_state & UI_FLAGS_ENABLE_VERBS) != 0, 0);
#endif
    draw_text(BLK_SCREEN_A, s, text, n, s->color);
    draw_text(BLK_SCREEN_B, s, text, n, s->color);
    return;
  }
  for (i = 0; i < kept_n; ++i) {
    if (kept[i].x == s->x && kept[i].y == s->y) forget(i);
  }
  if (n) {
    if (kept_n == KEEP_MAX) forget(0);
    for (;;) {
      for (i = 0, at = 0; i < kept_n; ++i) at += kept_len[i];
      if (at + n <= KEEP_CHARS || !kept_n) break;
      forget(0);
    }
    {
      KEPT_IN
      memcpy(kept_text + at, text, n);
      KEPT_OUT
    }
    kept_len[kept_n] = n;
    kept[kept_n++] = *s;
  }
  gfx_overlay_dirty(2, 1);
}

/* ---- verbs ---------------------------------------------------------------
 * In charset 1. A verb's place is a cell of 8 pixels (vm_state.verbs.x, y),
 * its letters narrower than that: the box it takes is what it is long. Long
 * answers in v4 have two or three lines, $FF between them here (the letters
 * 1 to 4 are the inventory's arrows). */
#ifdef SCUMM_V4
#define VERB_FONT 1
#else
#define VERB_FONT 0
#endif
#define VERBS     MAX_VERBS
static struct { uint8_t x, y; uint16_t w, sum; uint8_t color; } verb[VERBS];   /* w 0: not there */
#define LINES(v) ((uint8_t)(((v).color >> 4 & 3) + 1))   /* (in its colour, less 1) */

/* The screens' rows from `first` were wiped. (The sentence line above them
 * wasn't: forgotten, it would stay under the next one.) */
#ifdef SCUMM_V4
void v3_verbs_forget_all(void)          /* (no room to tell, and v4's scripts write it anew) */
{
  memset(verb, 0, sizeof verb);
#else
void v3_verbs_forget(uint8_t first)
{
  uint8_t i;
  for (i = 0; i < VERBS; ++i) {
    if (verb[i].y >= first) verb[i].w = 0;
  }
#endif
#ifdef HAS_PICVERBS
  v3_picdraw(PV_FORGET, 0, 0, 0);
#endif
}

static void line(uint8_t scr, uint16_t x0, uint8_t y, const char *s, uint8_t color)
{
  uint16_t x = x0;
  for (; *s; ++s) {
#ifdef SCUMM_V4
    if ((uint8_t)*s == 0xff) {
      x = x0;
      if ((y += 8) >= SCREEN_HEIGHT) return;
      continue;
    }
#endif
    x += fnt_draw(scr, x, y, (uint8_t)*s, color);
  }
}

/* Verb `slot` as `text` at a cell, centred on it if `center` (no text: it
 * goes away) */
void v3_verb_text(uint8_t slot, const char *text, uint8_t x, uint8_t y, uint8_t center, uint8_t color)
{
  uint16_t w = 0, sum = 0, px = (uint16_t)x << 3;
  const char *s;
#ifdef SCUMM_V4
  uint16_t longest = 0;
#endif
  fnt_select(VERB_FONT);
#ifndef SCUMM_V4
  fnt_outlined = 0;
#endif
  for (s = text; s && *s; ++s) {
    sum = (uint16_t)((sum << 3) + (sum >> 13) + (uint8_t)*s);
#ifdef SCUMM_V4
    if ((uint8_t)*s == 0xff) {
      if (w > longest) longest = w;
      w = 0;
      color += 0x10;
      continue;
    }
#endif
    w += fnt_width((uint8_t)*s);
  }
#ifdef SCUMM_V4
  if (longest > w) w = longest;
#endif
  if (center) {
    px = px > w >> 1 ? px - (w >> 1) : 0u;
  }
  if (center) color |= 0x80;               /* (kept with it) */
  center = verb[slot].w == w && verb[slot].sum == sum && verb[slot].y == y && verb[slot].x == x;
  if (center && verb[slot].color == color) return;
  gfx_cursor_hide();
  if (!center && verb[slot].w) {           /* what was there */
    uint16_t was = (uint16_t)verb[slot].x << 3;
    if (verb[slot].color & 0x80) was = was > verb[slot].w >> 1 ? was - (verb[slot].w >> 1) : 0u;
#ifdef SCUMM_V4
    {
      uint8_t top = (uint8_t)(verb[slot].y << 3), high = (uint8_t)(LINES(verb[slot]) << 3);
      if (high > SCREEN_HEIGHT - top) high = (uint8_t)(SCREEN_HEIGHT - top);
      wipe(was, top, verb[slot].w, high);
    }
#else
    wipe(was, (uint8_t)(verb[slot].y << 3), verb[slot].w, 8);
#endif
  }
  verb[slot].x = x;
  verb[slot].y = y;
  verb[slot].w = w;
  verb[slot].sum = sum;
  verb[slot].color = color;
  if (w) {
    color &= 0x8F;
    line(BLK_SCREEN_A, px, (uint8_t)(y << 3), text, color);
    line(BLK_SCREEN_B, px, (uint8_t)(y << 3), text, color);
  }
}

/* Verb `slot` in its colour, or lit; or its place cleared, if it isn't on */
void v3_verb_print(uint8_t slot, uint8_t lit)
{
  char text[VERB_NAME_MAX + 36];
  const char *s = vm_state.verbs.name[slot];
  char *d = text;
  uint8_t color, y = vm_state.verbs.y[slot];
  if (vm_state.verbs.id[slot] == 0xff || !vm_state.verbs.state[slot] || !s) {
    v3_verb_text(slot, 0, 0, 0, 0, 0);
    return;
  }
  while (*s && d < text + VERB_NAME_MAX) {
    if ((uint8_t)*s == 0xff && s[1] == 6) {      /* an object's name, read now */
      d = vm_append_object_name(vm_read_var((uint8_t)s[2]), d);
      s += 3;
    }
#ifdef SCUMM_V4
    else if ((uint8_t)*s >= 0xfe && s[1]) {      /* a new line: 1, or 8, which speech skips */
      *d++ = (char)0xff;
      s += 2;
    }
#endif
    else {
      *d++ = *s++;
    }
  }
  *d = 0;
  vm_state.verbs.len[slot] = (uint8_t)(d - text);
  color = lit ? vm_state.verbs.hicolor[slot] :
          vm_state.verbs.state[slot] == 2 ? vm_state.verbs.dimcolor[slot] : vm_state.verbs.color[slot];
  if (y >= 2 && (uint8_t)(y << 3) < PICTURE_END) {  /* in the picture: an overlay */
    v3_verb_text(slot, 0, 0, 0, 0, 0);
    gfx_print_interface_text(vm_state.verbs.x[slot], y, text, 0x80 | color);
  }
  else {
    v3_verb_text(slot, text, vm_state.verbs.x[slot], y, vm_state.verbs.center[slot], color);
  }
}

#ifdef SCUMM_V4
/* Overhead speech: over the actor's head (ScummVM CHARSET_1, for v4 and v5) */
static void overhead(uint8_t actor_id)
{
  const actor_v3_t *a = &actors.v3[actor_id];
  int16_t x = a->x - (int16_t)(camera_x - 20) * 8;
  int16_t y = a->y - a->elevation + (int16_t)v3_screen_top;
  y -= 80 - ((uint8_t)(255 - a->scale_y) * 5 >> 5);    /* (80, half that for the smallest) */
  if (y < 1) y = 1;
  if (x < 80) x = 80;
  if (x > 240) x = 240;
  v3_slot[0].x = x;
  v3_slot[0].y = y;
}
#endif

void v3_text_set(uint8_t slot, uint8_t op, int16_t a, int16_t b)
{
  v3_slot_t *s = v3_slot + slot;
  switch (op) {
#ifdef SCUMM_V4
  case TEXT_BEGIN: *s = s[2]; break;
#else
  case TEXT_BEGIN:                         /* (v3: place, height and colour last) */
    s->center = s[2].center;
    s->right = s[2].right;
    break;
#endif
  case TEXT_LASTS: s[2] = *s; break;
  case TEXT_SAID:                          /* speech has begun, by actor a */
    if (a == 0xff) message_color = s->color;
#ifdef SCUMM_V4
    else if (s->center & 2) overhead((uint8_t)a);
#endif
    break;
  case 0: s->x = a; s->y = b; s->center &= (uint8_t)~2; break;
  case 1: s->color = (uint8_t)a; break;
  case 2: s->right = a; break;
  case 4: s->center |= 1; break;
#ifdef SCUMM_V4
  case 6: s->center &= (uint8_t)~1; break;
#else
  case 6: s->height = (uint8_t)a; break;   /* v3's */
#endif
  case 7: s->center |= 2; break;
  }
}

/* the charset for what is printed from now on (cursorCommand 13) */
void v3_text_charset(uint8_t n)
{
  uint8_t i;
  for (i = 0; i < 4; ++i) v3_slot[i].center = (uint8_t)((v3_slot[i].center & 15) | (n << 4));
}

/* a verb in the picture (the renderer's overlays) */
void v3_font_line(uint8_t scr, uint8_t x, uint8_t y, const char *s, uint8_t color)
{
  fnt_select(VERB_FONT);
#ifndef SCUMM_V4
  fnt_outlined = 0;
#endif
  line(scr, (uint16_t)x << 3, (uint8_t)(y << 3), s, color);
}

/* the verb at a pixel, or 0xff */
uint8_t v3_verb_at(uint16_t px, uint8_t py)
{
  uint8_t i;
  for (i = 1; i < VERBS; ++i) {
    uint16_t x = (uint16_t)verb[i].x << 3;
    if (!verb[i].w || (uint8_t)((uint8_t)(py >> 3) - verb[i].y) >= LINES(verb[i])) continue;
    if (verb[i].color & 0x80) x = x > verb[i].w >> 1 ? x - (verb[i].w >> 1) : 0u;
    if (px >= x && px < x + verb[i].w) return i;
  }
  return 0xff;
}
#endif
