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
static uint8_t   box_n;                    /* boxes (drawBox) on show, below */
static uint8_t   low_box;                  /* a coloured box is under the picture */

/* Text and boxes belong to the room they were put in. */
static void room_check(void)
{
  if (kept_room != VAR_DIRECT8(VAR_SELECTED_ROOM)) {
    kept_room = VAR_DIRECT8(VAR_SELECTED_ROOM);
    kept_n = box_n = low_box = 0;
  }
}

/* Draw a string from cell (xc, row): lines broken at a newline code (1) or
 * at the last space when a line is wider than the room to cell rc (36 cells
 * when centred); a line starts at xc or is centred on it. (The settings are
 * in variables: a call with them as arguments costs more than the lot.) */
uint8_t d_row;                          /* (the renderer asks how far down) */
static uint8_t d_color, d_center, d_xc, d_rc, d_end;

static void set_text(const v3_slot_t *p, uint8_t color, int16_t x)
{
  d_color = color;
  d_center = p->center;
  d_xc = (uint8_t)(x >> 3);                 /* (a script's x is on the screen) */
  d_rc = (uint8_t)((p->right + 1) >> 3);
  d_row = (uint8_t)((p->y >> 3) + SCREEN_YOFF / 8);
  d_end = SPEECH_ROWS + SCREEN_YOFF / 8;
}

#if defined(GAME_LOOM) || defined(GAME_INDY3)
#define SPEECH_UNDER 1
/* With nothing showing below the picture (Loom's staff, Indy's verbs: a
 * cutscene), speech goes there, centred in the seven rows. */
#define LOW_ROW  ((SCREEN_YOFF + 144) / 8)
#define LOW_ROWS 7
#ifdef GAME_LOOM
#define LOW_MAX  3
#else
#define LOW_MAX  4
#endif
#ifdef GAME_LOOM
extern uint8_t v3_staff_shown;            /* v3_picdraw.c */
#define HUD_SHOWN()  v3_staff_shown
#else
uint8_t gfx_lower_used(void);             /* gfx_coco.c */
#define HUD_SHOWN()  (gfx_lower_used() || low_box)
#endif
extern uint8_t split_row0, split_rows;    /* sound_firq.asm: the picture */
uint8_t v3_speech_low;                    /* there is text below the picture */
static uint8_t low_top, low_rows;         /* ...on these text rows */
#else
#define LOW_ROW  0
#endif
#define NO_SCREEN  0xff
static void draw_lines(uint8_t scr, char *s, uint8_t n)
{
  uint8_t cap = d_center ? (uint8_t)(d_end != SPEECH_ROWS + SCREEN_YOFF / 8 ? 40 : 36) : (d_rc > d_xc ? d_rc - d_xc : 1);
  uint8_t from = 0, i, brk, len, col;
  while (from < n && d_row < d_end) {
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
    col = d_xc;
    if (d_center) {
      col = (uint8_t)(d_xc > (len >> 1) ? d_xc - (len >> 1) : 0);
    }
    if ((uint8_t)(col + len) > 40) {
      col = (uint8_t)(40 - len);        /* (a line is at most 40 long) */
    }
    brk = s[from + len];              /* (end the line in place, then put it back) */
    s[from + len] = 0;
    if (scr != NO_SCREEN) {             /* (else: just count the lines) */
      text_draw(scr, col, d_row, s + from, d_color, 0);
    }
    s[from + len] = (char)brk;
    from = i;
    ++d_row;
  }
}

/* drawBox: a filled rectangle on the picture (ScummVM drawBox: absolute
 * screen y, ends included). The renderer redraws the picture, so the boxes
 * are kept and put again, in order, under the text; a room change drops
 * them. The script's corners are taken as given (top left first, on the
 * screen), and x is kept in pixel pairs (2 pixels a byte): that is what
 * the games' scripts do, and checking costs more than a bank has to spare. */
#define BOX_MAX 4
typedef struct { uint16_t x, w; uint8_t y, h, c; } box_t;
static box_t   boxes[BOX_MAX];

void v3_draw_box(int16_t x, int16_t y, int16_t x2, int16_t y2, uint8_t color)
{
  box_t *b;
  int16_t t;
  if (x > x2) { t = x; x = x2; x2 = t; }          /* (ScummVM drawBox: swap, then clip) */
  if (y > y2) { t = y; y = y2; y2 = t; }
  if (x2 < 0 || x > 319 || y2 < 0 || y > 199) {
    return;
  }
  if (x < 0) x = 0;
  if (x2 > 319) x2 = 319;
  if (y < 0) y = 0;
  if (y2 > 199) y2 = 199;
  room_check();
  x &= 0xFFFE;
  x2 |= 1;
  /* Under the picture nothing is redrawn, so draw on both screens, once:
   * Indy's fight meters are many small changes, too many to keep. */
  if (y >= 144) {
    if (color) {
      low_box = 1;
    }
    else if (!x && x2 == 319 && y <= 150) {
      low_box = 0;
    }
    video_fill_rect(BLK_SCREEN_A, x, y + SCREEN_YOFF, x2 - x + 1, y2 - y + 1, color);
    video_fill_rect(BLK_SCREEN_B, x, y + SCREEN_YOFF, x2 - x + 1, y2 - y + 1, color);
    return;
  }
  for (b = boxes + box_n; b-- > boxes; ) {       /* merge: a box the new one covers is gone, */
    if (b->x >= (uint16_t)x && b->x + b->w - 1 <= (uint16_t)x2 &&
        b->y >= y && (int16_t)b->y + b->h - 1 <= y2) {
      box_t *c;
      for (c = b; c < boxes + box_n - 1; ++c) *c = c[1];   /* (the rest keep their order) */
      --box_n;
    }
  }
  if (box_n == BOX_MAX) {                        /* (still full: the newest is replaced) */
    --box_n;
  }
  b = boxes + box_n++;
  b->x = (uint16_t)x;
  b->w = (uint16_t)x2 - b->x + 1;
  b->y = (uint8_t)y;
  b->h = (uint8_t)(y2 - y + 1);
  b->c = color;
  gfx_overlay_dirty(4, 1);
}

static void boxes_draw(uint8_t scr)
{
  box_t *b;
  for (b = boxes; b < boxes + box_n; ++b) {
    video_fill_rect(scr, b->x, (uint16_t)b->y + SCREEN_YOFF, b->w, b->h, b->c);
  }
}

/* The renderer's hook: the text that stays and the speech, on screen scr. */
void v3_text_draw(uint8_t scr)
{
  uint8_t i;
  room_check();
  boxes_draw(scr);
  for (i = 0; i < kept_n; ++i) {
    set_text(&kept[i], kept[i].color, kept[i].x);
    draw_lines(scr, kept_text[i], (uint8_t)strlen(kept_text[i]));
  }
#if !SCREEN_YOFF
  if (print_message_ptr
#ifdef SPEECH_UNDER
      && !v3_speech_low
#endif
      ) {
    set_text(&v3_slot[0], message_color, v3_slot[0].x);
    draw_lines(scr, print_message_ptr, print_message_num_chars);
  }
#endif
}

#ifdef SPEECH_UNDER
/* Speech under the picture, on both screens (on 0: take it away). Loom's also
 * goes above the picture while its staff shows; Indy 3's is then drawn over
 * the picture by v3_text_draw. */
void v3_speech_draw(uint8_t on)
{
  uint8_t scr = BLK_SCREEN_A;
  uint8_t was = v3_speech_low;
  uint8_t low = (uint8_t)(!HUD_SHOWN() &&
                          (uint8_t)(split_row0 + split_rows) <= LOW_ROW * 8);
  uint8_t top = LOW_ROW, rows = 0;
  v3_speech_low = (uint8_t)(low && on && print_message_ptr);
  if (v3_speech_low) {                    /* count its lines, to centre them */
    d_center = 1;
    d_xc = 20;
    d_row = 0;
    d_end = LOW_MAX;
    draw_lines(NO_SCREEN, print_message_ptr, print_message_num_chars);
    rows = d_row;
    top = (uint8_t)(LOW_ROW + ((LOW_ROWS - rows) >> 1));
  }
  for (;;) {
#if SCREEN_YOFF
    video_fill_rect(scr, 0, 0, 320, SCREEN_YOFF, 0);
#endif
    if (was) {              /* (before the staff is drawn there again) */
      video_fill_rect(scr, 0, low_top * 8, 320, (uint16_t)low_rows * 8, 0);
    }
    if (on && print_message_ptr && (SCREEN_YOFF || low)) {
      d_color = message_color;
      d_center = 1;
      d_xc = 20;
      d_row = low ? top : 0;
      d_end = d_row + (low ? LOW_MAX : 3);
      draw_lines(scr, print_message_ptr, print_message_num_chars);
    }
    if (scr == BLK_SCREEN_B) break;
    scr = BLK_SCREEN_B;
  }
  low_top = top;          /* what to wipe next time */
  low_rows = rows;
}
#endif

/* Text that stays (print(254, ...)): until the room changes or it is put
 * again at the same place. v3_text_slot picks its entry (and the text is
 * built in it), v3_text_keep makes it show. */
char *v3_text_slot(void)
{
  uint8_t i;
  const v3_slot_t *s = v3_slot + 1;
  room_check();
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
  /* Under the picture (the sampler's "BARNETT COLLEGE" lines) nothing is
   * redrawn: draw on both screens, once; a drawBox takes it away. */
  if (v3_slot[1].y >= 144) {
    uint8_t scr = BLK_SCREEN_A;
    for (;;) {
      set_text(&kept[kept_at], kept[kept_at].color, kept[kept_at].x);
      d_end = 25 + SCREEN_YOFF / 8;
      draw_lines(scr, kept_text[kept_at], (uint8_t)strlen(kept_text[kept_at]));
      if (scr == BLK_SCREEN_B) break;
      scr = BLK_SCREEN_B;
    }
    --kept_n;                   /* (nothing to draw again) */
    return;
  }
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
