/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Classic costume scaling adapted from ScummVM's costume.cpp and
 * base-costume.cpp. See COPYRIGHT.SCUMMVM. GPL-3.0-or-later.
 * Fixed code: canvas access temporarily borrows the two code-bank slots. */
#ifdef GAME_LOOM
extern unsigned char canvas_first;      /* (gfx.h) */
#define ACT_BLOCK canvas_first
#else
#define ACT_BLOCK BLK_ACTOR_WORK
#endif
#include "actor_scale.h"
#include "gime.h"
#include "memmap.h"

const uint8_t actor_scale_table[256] = {   /* (not static: the asm) */
	0xFF, 0xFD, 0x7D, 0xBD, 0x3D, 0xDD, 0x5D, 0x9D,
	0x1D, 0xED, 0x6D, 0xAD, 0x2D, 0xCD, 0x4D, 0x8D,
	0x0D, 0xF5, 0x75, 0xB5, 0x35, 0xD5, 0x55, 0x95,
	0x15, 0xE5, 0x65, 0xA5, 0x25, 0xC5, 0x45, 0x85,
	0x05, 0xF9, 0x79, 0xB9, 0x39, 0xD9, 0x59, 0x99,
	0x19, 0xE9, 0x69, 0xA9, 0x29, 0xC9, 0x49, 0x89,
	0x09, 0xF1, 0x71, 0xB1, 0x31, 0xD1, 0x51, 0x91,
	0x11, 0xE1, 0x61, 0xA1, 0x21, 0xC1, 0x41, 0x81,
	0x01, 0xFB, 0x7B, 0xBB, 0x3B, 0xDB, 0x5B, 0x9B,
	0x1B, 0xEB, 0x6B, 0xAB, 0x2B, 0xCB, 0x4B, 0x8B,
	0x0B, 0xF3, 0x73, 0xB3, 0x33, 0xD3, 0x53, 0x93,
	0x13, 0xE3, 0x63, 0xA3, 0x23, 0xC3, 0x43, 0x83,
	0x03, 0xF7, 0x77, 0xB7, 0x37, 0xD7, 0x57, 0x97,
	0x17, 0xE7, 0x67, 0xA7, 0x27, 0xC7, 0x47, 0x87,
	0x07, 0xEF, 0x6F, 0xAF, 0x2F, 0xCF, 0x4F, 0x8F,
	0x0F, 0xDF, 0x5F, 0x9F, 0x1F, 0xBF, 0x3F, 0x7F,
	0x00, 0x80, 0x40, 0xC0, 0x20, 0xA0, 0x60, 0xE0,
	0x10, 0x90, 0x50, 0xD0, 0x30, 0xB0, 0x70, 0xF0,
	0x08, 0x88, 0x48, 0xC8, 0x28, 0xA8, 0x68, 0xE8,
	0x18, 0x98, 0x58, 0xD8, 0x38, 0xB8, 0x78, 0xF8,
	0x04, 0x84, 0x44, 0xC4, 0x24, 0xA4, 0x64, 0xE4,
	0x14, 0x94, 0x54, 0xD4, 0x34, 0xB4, 0x74, 0xF4,
	0x0C, 0x8C, 0x4C, 0xCC, 0x2C, 0xAC, 0x6C, 0xEC,
	0x1C, 0x9C, 0x5C, 0xDC, 0x3C, 0xBC, 0x7C, 0xFC,
	0x02, 0x82, 0x42, 0xC2, 0x22, 0xA2, 0x62, 0xE2,
	0x12, 0x92, 0x52, 0xD2, 0x32, 0xB2, 0x72, 0xF2,
	0x0A, 0x8A, 0x4A, 0xCA, 0x2A, 0xAA, 0x6A, 0xEA,
	0x1A, 0x9A, 0x5A, 0xDA, 0x3A, 0xBA, 0x7A, 0xFA,
	0x06, 0x86, 0x46, 0xC6, 0x26, 0xA6, 0x66, 0xE6,
	0x16, 0x96, 0x56, 0xD6, 0x36, 0xB6, 0x76, 0xF6,
	0x0E, 0x8E, 0x4E, 0xCE, 0x2E, 0xAE, 0x6E, 0xEE,
	0x1E, 0x9E, 0x5E, 0xDE, 0x3E, 0xBE, 0x7E, 0xFE
};

#ifdef _CMOC_VERSION_
/* The same as the C below (which is what it does, a pixel at a time: with
 * three pirates walking on Monkey Island's dock that was two thirds of the
 * time). A cel is stored down its columns, as the canvas is, so a column is
 * its runs of one colour, each a loop of rows to keep or skip. */
const uint8_t *asc_src;
uint8_t *asc_dst, *asc_lim;       /* where the column's next pixel goes; its end */
uint16_t asc_run;                 /* what's left of the run (it can go on in the next column) */
uint8_t asc_palette[16];          /* 0 for the transparent one */
uint8_t asc_pixel, asc_rows, asc_n, asc_phase, asc_scale, asc_draw;

static void column(void)
{
  asm {
        pshs    y,u
        ldx     asc_src
        ldu     asc_dst
@next   ldd     asc_run
        bne     @have
        ldy     #_asc_palette
        ldb     ,x+
        tfr     b,a
        lsra
        lsra
        lsra
        lsra
        lda     a,y
        sta     asc_pixel
        clra
        andb    #15
        bne     @got
        ldb     ,x+
        bne     @got
        inca                    ; 0: 256
@got    std     asc_run
@have   tsta
        bne     @all
        cmpb    asc_rows
        bls     @some
@all    ldb     asc_rows
@some   stb     asc_n
        ldd     asc_run
        subb    asc_n
        sbca    #0
        std     asc_run
        lda     asc_rows
        suba    asc_n
        sta     asc_rows
        tst     asc_draw
        beq     @done
        ldy     #_actor_scale_table+128 ; (B indexes it as -128..127)
        tst     asc_pixel
        beq     @clear0
        pshs    u
        ldd     asc_lim
        subd    ,s++
        tsta
        bne     @pixel0
        cmpb    asc_n
        bhs     @pixel0
        ldb     asc_phase
@pixelc lda     b,y
        cmpa    asc_scale
        bhi     @skipc
        cmpu    asc_lim
        bhs     @skipc
        lda     asc_pixel
        sta     ,u+
@skipc  incb
        dec     asc_n
        bne     @pixelc
        bra     @phase
@clear0 ldb     asc_phase
@clear  lda     b,y
        cmpa    asc_scale
        bhi     @over
        leau    1,u
@over   incb
        dec     asc_n
        bne     @clear
        bra     @phase
@pixel0 ldb     asc_phase
@pixl   lda     b,y
        cmpa    asc_scale
        bhi     @skip
        lda     asc_pixel
        sta     ,u+
@skip   incb
        dec     asc_n
        bne     @pixl
@phase  stb     asc_phase
@done   tst     asc_rows
        lbne    @next
        stx     asc_src
        puls    u,y
  }
}

void actor_scaled_cel(uint16_t canvas, uint8_t canvas_h, uint8_t canvas_w,
    int16_t x, uint8_t y, const uint8_t *cel, uint8_t mirror,
    const uint8_t *remap, uint8_t sx, uint8_t sy, uint8_t px, uint8_t py)
{
  uint16_t width = *(const uint16_t *)cel;
  uint16_t dx;
  uint8_t *top;
  uint8_t height = cel[3], i, saved1, saved2;
  if (!width || !height || cel[2] || !sx || !sy) return;
  dx = x;
  if (mirror) dx += actor_scale_count(px, -1, width, sx) - 1;
  for (i = 0; i < 16; ++i) asc_palette[i] = remap[i] | 0x10;  /* (in the caller's bank) */
  asc_palette[0] = 0;
  asc_src = cel + 12;
  asc_run = 0;
  asc_scale = sy - 1;           /* (255 keeps every row) */
  saved1 = GIME_MMU(1) & 0x3F;
  saved2 = GIME_MMU(2) & 0x3F;
  GIME_MMU(1) = ACT_BLOCK;
  GIME_MMU(2) = ACT_BLOCK + 1;
  top = (uint8_t *)(0x2000u + canvas + dx * canvas_h);
  do {
    uint8_t take = actor_scale_table[px] <= (uint8_t)(sx - 1);
    asc_draw = take && dx < canvas_w && y < canvas_h && (uint16_t)top < 0x6000u;
    asc_dst = top + y;
    asc_lim = top + canvas_h;
    if ((uint16_t)asc_lim > 0x6000u) asc_lim = (uint8_t *)0x6000u;
    asc_phase = py ^ 0x80;
    asc_rows = height;
    column();
    if (mirror) {
      --px;
      if (take) { --dx; top -= canvas_h; }
    } else {
      ++px;
      if (take) { ++dx; top += canvas_h; }
    }
  } while (--width);
  GIME_MMU(1) = saved1;
  GIME_MMU(2) = saved2;
}
#else
static uint8_t keep(uint8_t phase, uint8_t scale)
{
  return scale == 255 || actor_scale_table[phase] < scale;
}

void actor_scaled_cel(uint16_t canvas, uint8_t canvas_h, uint8_t canvas_w,
    int16_t x, uint8_t y, const uint8_t *cel, uint8_t mirror,
    const uint8_t *remap, uint8_t sx, uint8_t sy, uint8_t px, uint8_t py)
{
  uint16_t width = *(const uint16_t *)cel;
  uint16_t height = ((uint16_t)cel[2] << 8) | cel[3];
  uint16_t col, row, run = 0, out_col = 0, scaled_w;
  uint8_t palette[16], color = 0, i, saved1, saved2;
  const uint8_t *src = cel + 12;
  if (!width || !height) return;
  scaled_w = actor_scale_count(px, mirror ? -1 : 1, width, sx);
  if (!scaled_w) return;
  /* remap belongs to the caller's bank: copy before mapping it out. */
  for (i = 0; i < 16; ++i) palette[i] = remap[i];
  saved1 = GIME_MMU(1) & 0x3F;
  saved2 = GIME_MMU(2) & 0x3F;
  GIME_MMU(1) = ACT_BLOCK;
  GIME_MMU(2) = ACT_BLOCK + 1;
  for (col = 0; col < width; ++col) {
    uint8_t phase_y = py;
    uint8_t take_x = keep(px, sx);
    uint16_t out_row = 0;
    uint16_t dx = x + (mirror ? scaled_w - 1 - out_col : out_col);
    for (row = 0; row < height; ++row) {
      uint8_t take_y = keep(phase_y++, sy);
      if (!run) {
        uint8_t b = *src++;
        color = b >> 4;
        run = b & 15;
        if (!run) {
          run = *src++;
          if (!run) run = 256;
        }
      }
      --run;
      if (take_y) {
        uint16_t dy = y + out_row++;
        if (take_x && color && dx < canvas_w && dy < canvas_h) {
          uint16_t off = canvas + dx * canvas_h + dy;
          if (off < 0x4000u) *((uint8_t *)(0x2000u + off)) = palette[color] | 0x10;
        }
      }
    }
    if (take_x) ++out_col;
    px += mirror ? -1 : 1;
  }
  GIME_MMU(1) = saved1;
  GIME_MMU(2) = saved2;
}
#endif
