/* SPUTM-CoCo - text in the game's own fonts (V3_FONTS), in place of the 8x8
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
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifdef V3_FONTS
#include <stdint.h>
#include <string.h>
#include "vm.h"
#include "gfx.h"
#include "actor.h"
#include "platform.h"
#include "memmap.h"
#include "room.h"
#include "v3_picverbs.h"

/* v3_font.asm */
extern uint8_t fnt_height;
void    fnt_select(uint8_t charset);
uint8_t fnt_width(uint8_t c);
uint8_t fnt_draw(uint8_t screen_block, uint16_t x, uint8_t y, uint8_t c, uint8_t colour);

extern uint8_t split_row0, split_rows;     /* sound_firq.asm: the picture */
#define PICTURE_END ((uint8_t)(split_row0 + split_rows))

#define KEEP_MAX   10                      /* texts that stay (print(254)) */
#define KEEP_CHARS 400                     /*  and their letters */
static v3_slot_t kept[KEEP_MAX];
static uint8_t   kept_len[KEEP_MAX];
static char      kept_text[KEEP_CHARS];
static uint8_t   kept_n, kept_room;
static uint8_t   box_n;                    /* boxes (drawBox) on show, below */
static uint8_t   low_box;
static uint8_t   low_y0, low_y1;           /* speech is below the picture there */
static uint8_t   end_y;                    /* one past the last draw_text's */

/* Text and boxes belong to the room they were put in. */
static void room_check(void)
{
  if (kept_room != VAR_DIRECT8(VAR_SELECTED_ROOM)) {
    kept_room = VAR_DIRECT8(VAR_SELECTED_ROOM);
    kept_n = box_n = low_box = 0;
  }
}

#include "script_v3_box.inc"

static void draw_text(uint8_t scr, const v3_slot_t *p, const char *s, uint8_t n, uint8_t color)
{
  int16_t room, w, before, x;
  uint8_t i, from = 0, end, space, c, y = (uint8_t)p->y;
  fnt_select(p->center >> 4);
  room = p->right - p->x - 1;
  if (p->center & 1) {
    if (room > p->x) room = p->x;
    room <<= 1;
  }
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
    if (x < 0) x = 0;
    for (; from < end; ++from) {
      x += fnt_draw(scr, (uint16_t)x, y, (uint8_t)s[from], color);
    }
    from = i;
    y = (uint8_t)(y + fnt_height);
  }
  end_y = y;
  if ((uint8_t)p->y < v3_text_y0) v3_text_y0 = (uint8_t)p->y;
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
  for (i = 0; i < kept_n; ++i) {
    draw_text(scr, &kept[i], kept_text + at, kept_len[i], kept[i].color);
    at += kept_len[i];
  }
  if (print_message_ptr) {
    draw_text(scr, &v3_slot[0], print_message_ptr, print_message_num_chars, message_color);
    if (end_y > PICTURE_END) {
      low_y0 = (uint8_t)v3_slot[0].y;
      if (low_y0 < PICTURE_END) low_y0 = PICTURE_END;
      low_y1 = end_y > SCREEN_HEIGHT ? SCREEN_HEIGHT : end_y;
    }
  }
}

/* Speech changes: what of it was below the picture goes, as nothing else
 * redraws there. */
void v3_text_wipe(void)
{
  if (low_y1) {
    video_fill_rect(BLK_SCREEN_A, 0, low_y0, 320, low_y1 - low_y0, 0);
    video_fill_rect(BLK_SCREEN_B, 0, low_y0, 320, low_y1 - low_y0, 0);
    low_y1 = 0;
  }
}

static void forget(uint8_t i)
{
  uint8_t k;
  uint16_t at = 0;
  for (k = 0; k < i; ++k) at += kept_len[k];
  for (k = kept_len[i]; at + k < KEEP_CHARS; ++at) kept_text[at] = kept_text[at + k];
  for (--kept_n; i < kept_n; ++i) {
    kept[i] = kept[i + 1];
    kept_len[i] = kept_len[i + 1];
  }
}

/* Text that stays (print(254, ...)): until the room changes or it is put
 * again at the same place. Below the picture nothing is redrawn: it is drawn
 * on both screens, once, and a drawBox takes it away. */
void v3_text_put(const char *text)
{
  const v3_slot_t *s = v3_slot + 1;
  uint8_t i, n = (uint8_t)strlen(text);
  uint16_t at = 0;
  room_check();
  if (s->y >= PICTURE_END) {
    /* over a verb's picture, perhaps, that is still to be drawn */
    v3_picdraw(PV_DRAW, 0, (ui_state & UI_FLAGS_ENABLE_VERBS) != 0, 0);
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
    memcpy(kept_text + at, text, n);
    kept_len[kept_n] = n;
    kept[kept_n++] = *s;
  }
  gfx_overlay_dirty(2, 1);
}

/* ---- verbs ---------------------------------------------------------------
 * In charset 1. A verb's place is a cell of 8 pixels (vm_state.verbs.x, y),
 * its letters narrower than that: the box it takes is what it is long. */
#define VERB_FONT 1
#define VERBS     MAX_VERBS
static struct { uint8_t x, y; uint16_t w, sum; uint8_t color; } verb[VERBS];   /* w 0: not there */

/* the screens' lower rows were wiped */
void v3_verbs_forget(void)
{
  memset(verb, 0, sizeof verb);
  v3_picdraw(PV_FORGET, 0, 0, 0);
}

static void line(uint8_t scr, uint16_t x, uint8_t y, const char *s, uint8_t color)
{
  for (; *s; ++s) x += fnt_draw(scr, x, y, (uint8_t)*s, color);
}

/* Verb `slot` as `text` at a cell, centred on it if `center` (no text: it
 * goes away) */
void v3_verb_text(uint8_t slot, const char *text, uint8_t x, uint8_t y, uint8_t center, uint8_t color)
{
  uint16_t w = 0, sum = 0, px = (uint16_t)x << 3;
  const char *s;
  fnt_select(VERB_FONT);
  for (s = text; s && *s; ++s) {
    w += fnt_width((uint8_t)*s);
    sum = (uint16_t)((sum << 3) + (sum >> 13) + (uint8_t)*s);
  }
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
    video_fill_rect(BLK_SCREEN_A, was, (uint16_t)verb[slot].y << 3, verb[slot].w, 8, 0);
    video_fill_rect(BLK_SCREEN_B, was, (uint16_t)verb[slot].y << 3, verb[slot].w, 8, 0);
  }
  verb[slot].x = x;
  verb[slot].y = y;
  verb[slot].w = w;
  verb[slot].sum = sum;
  verb[slot].color = color;
  if (w) {
    line(BLK_SCREEN_A, px, (uint8_t)(y << 3), text, color);
    line(BLK_SCREEN_B, px, (uint8_t)(y << 3), text, color);
  }
}

/* Verb `slot` in its colour, or lit; or its place cleared, if it isn't on */
void v3_verb_print(uint8_t slot, uint8_t lit)
{
  char text[80];
  const char *s = vm_state.verbs.name[slot];
  char *d = text;
  uint8_t color, y = vm_state.verbs.y[slot];
  if (vm_state.verbs.id[slot] == 0xff || !vm_state.verbs.state[slot] || !s) {
    v3_verb_text(slot, 0, 0, 0, 0, 0);
    return;
  }
  while (*s && d < text + 60) {
    if ((uint8_t)*s == 0xff && s[1] == 6) {      /* an object's name, read now */
      d = vm_append_object_name(vm_read_var((uint8_t)s[2]), d);
      s += 3;
    }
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

void v3_text_set(uint8_t slot, uint8_t op, int16_t a, int16_t b)
{
  v3_slot_t *s = v3_slot + slot;
  switch (op) {
  case TEXT_BEGIN: *s = s[2]; break;
  case TEXT_LASTS: s[2] = *s; break;
  case TEXT_SAID:                          /* speech has begun, by actor a */
    if (a == 0xff) message_color = s->color;
    else if (s->center & 2) overhead((uint8_t)a);
    break;
  case 0: s->x = a; s->y = b; s->center &= (uint8_t)~2; break;
  case 1: s->color = (uint8_t)a; break;
  case 2: s->right = a; break;
  case 4: s->center |= 1; break;
  case 6: s->center &= (uint8_t)~1; break;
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
  line(scr, (uint16_t)x << 3, (uint8_t)(y << 3), s, color);
}

/* the verb at a pixel, or 0xff */
uint8_t v3_verb_at(uint16_t px, uint8_t py)
{
  uint8_t i;
  for (i = 1; i < VERBS; ++i) {
    uint16_t x = (uint16_t)verb[i].x << 3;
    if (!verb[i].w || (uint8_t)(py >> 3) != verb[i].y) continue;
    if (verb[i].color & 0x80) x = x > verb[i].w >> 1 ? x - (verb[i].w >> 1) : 0u;
    if (px >= x && px < x + verb[i].w) return i;
  }
  return 0xff;
}
#endif
