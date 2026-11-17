/* SPUTM-CoCo - v3 text on the picture: where print puts the speech and the
 * text that stays (print at / centre / clipped / overhead). Both are drawn
 * over the picture after every redraw (the renderer calls v3_text_draw),
 * like the verbs of the save screen.
 *
 * ScummVM: ScummEngine_v5::decodeParseString (a string slot's position,
 * colour, right edge and centring stay from one print to the next) and
 * displayDialog (overhead speech: the actor's x, clamped to 80..240, at the
 * top). The text is the 8x8 font on the 40x25 grid, so a position is
 * rounded to a cell. The speech is not copied: it is drawn from the VM's
 * message buffer for as long as the VM shows it. Built only for the v3 games
 * and kept in bank 1 with script.c, whose bank has the room.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <stdint.h>
#include <string.h>
#include "vm.h"
#include "gfx.h"
#include "platform.h"
#include "memmap.h"
#include "room.h"

#define KEEP_MAX 2            /* texts that stay (print(254)) at once */
#define SPEECH_ROWS 18        /* rows 18 and up are the verbs */

/* print's string slots (0: speech, 1: text that stays): where the next
 * string goes. print_v3 (script_v3.inc) fills them in. */
v3_slot_t v3_slot[2];
uint8_t v3_screen_top, v3_screen_bottom;   /* screen(top, bottom) */

static v3_slot_t kept[KEEP_MAX];           /* where, in what colour */
static char      kept_text[KEEP_MAX][V3_KEEP_LEN];
static uint8_t   kept_n, kept_room, kept_at;

/* Draw a string from cell (xc, row): lines broken at a newline code (1) or
 * at the last space when a line is wider than the room to cell rc (36 cells
 * when centred); a line starts at xc or is centred on it. (The settings are
 * in variables: a call with them as arguments costs more than the lot.) */
static uint8_t d_color, d_center, d_row, d_xc, d_rc;

static void set_text(const v3_slot_t *p, uint8_t color, int16_t x)
{
  d_color = color;
  d_center = p->center;
  d_xc = x < 0 ? 0 : x > 319 ? 39 : (uint8_t)(x >> 3);
  d_rc = p->right > 319 ? 40 : (uint8_t)((p->right + 1) >> 3);
  d_row = p->y < 8 ? 0 : (uint8_t)(p->y >> 3);
}

static void draw_lines(uint8_t scr, char *s, uint8_t n)
{
  uint8_t cap = d_center ? 36 : (d_rc > d_xc ? d_rc - d_xc : 1);
  uint8_t from = 0, i, brk, len, col;
  while (from < n && d_row < SPEECH_ROWS) {
    brk = 0xff;
    for (i = from; i < n && s[i] != 1 && (uint8_t)(i - from) < cap; ++i) {
      if (s[i] == ' ') {
        brk = i;
      }
    }
    len = (uint8_t)(i - from);
    if (i < n && s[i] != 1 && brk != 0xff && brk > from) {
      len = (uint8_t)(brk - from);
      i = (uint8_t)(brk + 1);
    }
    else if (i < n && s[i] == 1) {
      ++i;
    }
    if (len) {
      col = d_xc;
      if (d_center) {
        col = (uint8_t)(d_xc > (len >> 1) ? d_xc - (len >> 1) : 0);
      }
      if ((uint8_t)(col + len) > 40) {
        col = (uint8_t)(40 - len);        /* (a line is at most 40 long) */
      }
      brk = s[from + len];              /* (end the line in place, then put it back) */
      s[from + len] = 0;
      text_draw(scr, col, d_row, s + from, d_color, 0);
      s[from + len] = (char)brk;
    }
    from = i;
    ++d_row;
  }
}

/* The renderer's hook: the text that stays and the speech, on screen scr. */
void v3_text_draw(uint8_t scr)
{
  uint8_t i;
  if (kept_n && kept_room != VAR_DIRECT8(VAR_SELECTED_ROOM)) {
    kept_n = 0;                       /* (from another room) */
  }
  for (i = 0; i < kept_n; ++i) {
    set_text(&kept[i], kept[i].color, kept[i].x);
    draw_lines(scr, kept_text[i], (uint8_t)strlen(kept_text[i]));
  }
  if (print_message_ptr) {
    set_text(&v3_slot[0], message_color, v3_slot[0].x);
    draw_lines(scr, print_message_ptr, print_message_num_chars);
  }
}

/* Text that stays (print(254, ...)): until the room changes or it is put
 * again at the same place. v3_text_slot picks its entry (and the text is
 * built in it), v3_text_keep makes it show. */
char *v3_text_slot(void)
{
  uint8_t i;
  const v3_slot_t *s = &v3_slot[1];
  if (kept_room != VAR_DIRECT8(VAR_SELECTED_ROOM)) {
    kept_n = 0;
  }
  kept_room = VAR_DIRECT8(VAR_SELECTED_ROOM);
  for (i = 0; i < kept_n && !(kept[i].x == s->x && kept[i].y == s->y); ++i) {
  }
  if (i == KEEP_MAX) {
    i = 0;
  }
  if (i == kept_n) {
    ++kept_n;
  }
  kept_at = i;
  return kept_text[i];
}

void v3_text_keep(void)
{
  kept[kept_at] = v3_slot[1];
  gfx_overlay_dirty(2, 1);
}

/* The game starts: ScummVM's defaults for the string slots (v3: position
 * 0, 0; colour 15; right edge 319) and the picture's 16..144. (Not
 * initialised data: that would take the fixed data window; the kept
 * texts start empty as bss.) */
void v3_text_init(void)
{
  memset(v3_slot, 0, sizeof v3_slot);
  v3_slot[0].right = v3_slot[1].right = 319;
  v3_slot[0].color = v3_slot[1].color = 15;
  v3_screen_top = 16;
  v3_screen_bottom = 144;
}
