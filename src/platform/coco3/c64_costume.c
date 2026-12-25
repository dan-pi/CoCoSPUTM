/* SPUTM-CoCo - a C64 costume into the engine's costume format, as it loads
 * (Makefile C64ACTORS=1). tools/coco3/c64actors.py describes the disk entry
 * and is this, byte for byte.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */
#include "c64_costume.h"
#include "map.h"

#define OUT      ((uint8_t *)0x8000u)   /* + the entry's offset */

static const uint8_t *src;              /* the C64 costume, moved up */
static uint8_t *out;                    /* the engine's one */
static uint16_t at;                     /* bytes written */
static uint8_t colour[4];
static int16_t shift_x, shift_y;
static uint8_t column[256];            /* a cel column's bytes */

#define LE(o)     ((uint16_t)(src[o] | ((uint16_t)src[(o) + 1] << 8)))
#define PUT16(o, v) (*(uint16_t *)(out + (o)) = (uint16_t)(v))
#define S8(o)     s8(o)

static void emit(uint8_t b) { out[at++] = b; }
static int16_t s8(uint16_t o)           /* (a signed byte, widened) */
{
  uint16_t v = src[o];
  if (v & 0x80) v |= 0xFF00u;
  return (int16_t)v;
}

/* One cel; its header is at src + c. */
static void cel(uint16_t c)
{
  uint8_t w = src[c], h = src[c + 1];
  uint16_t p = c + 6;
  uint8_t left = 0, again = 0, value = 0;
  uint8_t wc, r, k, shift, pixel, run;

  PUT16(at, (uint16_t)w * 4);
  PUT16(at + 2, h);
  PUT16(at + 4, (S8(c + 2) << 3) + shift_x);
  PUT16(at + 6, shift_y - S8(c + 3));
  PUT16(at + 8, S8(c + 4) << 3);
  PUT16(at + 10, S8(c + 5));
  at += 12;
  for (wc = 0; wc < w; ++wc) {
    for (r = 0; r < h; ++r) {
      if (!left) {
        k = src[p++];
        left = k & 0x7F;
        again = k & 0x80;
        if (again) value = src[p++];
      }
      if (!again) value = src[p++];
      --left;
      column[r] = value;
    }
    for (shift = 6, k = 0; k < 4; ++k, shift -= 2) {
      for (r = 0; r < h; ) {
        pixel = (column[r] >> shift) & 3;
        run = 0;
        do {
          ++run;
          ++r;
        } while (r < h && run < 255 && ((column[r] >> shift) & 3) == pixel);
        if (run < 16) emit(colour[pixel] | run);
        else { emit(colour[pixel]); emit(run); }
      }
    }
  }
}

static void convert(void)
{
  uint16_t n = LE(0);
  uint16_t anims = (uint16_t)src[4] + 1;
  uint16_t cmds = LE(6);
  uint16_t table[8], sorted[8], table_at[8];
  uint16_t slots;
  uint16_t first = n - 4, end, o, c, i, j, a, p;
  uint8_t k, m, mask, limbs = 0;

  for (k = 0; k < 8; ++k) table[k] = LE(8 + 2 * k);
  for (k = 0; k < 8; ++k) {             /* their offsets, ascending, once */
    for (m = 0; m < limbs && sorted[m] != table[k]; ++m) {
    }
    if (m < limbs) continue;
    for (m = limbs++; m && sorted[m - 1] > table[k]; --m) sorted[m] = sorted[m - 1];
    sorted[m] = table[k];
  }
  for (k = 0; k < limbs; ++k) {         /* where the cels begin */
    for (o = sorted[k]; o < (k + 1 < limbs ? sorted[k + 1] : first) && 4 + o + 1 < n; o += 2) {
      c = LE(4 + o);
      if (c && 4 + c + 6 <= n && c < first) first = c;
    }
  }

  at = 41 + 2 * anims;
  for (i = 0; i < at; ++i) out[i] = 0;
  for (i = 0; i < anims; ++i) {
    a = LE(24 + 2 * i);
    if (!a) continue;
    PUT16(41 + 2 * i, at);
    p = 4 + a;
    mask = src[p++];
    emit(mask);
    emit(0);
    for (m = 0x80; m; m >>= 1) {
      if (!(mask & m)) continue;
      k = src[p++];
      emit(k);
      if (k != 0xFF) emit(src[p++]);
    }
  }
  PUT16(7, at);
  for (o = cmds; o < sorted[0]; ++o) emit(src[4 + o]);
  /* The limbs' cel tables: the C64 offsets first, then each cel converted
   * once and every entry for it pointed there (bit 15: done). */
  slots = at;
  for (k = 0; k < limbs; ++k) {
    end = k + 1 < limbs ? sorted[k + 1] : first;
    table_at[k] = at;
    for (o = sorted[k]; o < end; o += 2) {
      c = LE(4 + o);
      if (4 + c + 6 > n) c = 0;
      PUT16(at, c);
      at += 2;
    }
  }
  end = at;
  for (i = slots; i < end; i += 2) {
    c = *(uint16_t *)(out + i);
    if (!c || (c & 0x8000)) continue;
    a = at | 0x8000;
    for (j = i; j < end; j += 2) {
      if (*(uint16_t *)(out + j) == c) PUT16(j, a);
    }
    cel(4 + c);
  }
  for (i = slots; i < end; i += 2) *(uint16_t *)(out + i) &= 0x7FFF;
  for (i = 0; i < 16; ++i) {
    for (k = 0; sorted[k] != table[i & 7]; ++k) {
    }
    PUT16(9 + 2 * i, table_at[k]);
  }
  out[4] = (uint8_t)(anims - 1);
  out[5] = 0x59;
  out[6] = 1;
  PUT16(0, at);
  PUT16(2, 0);
}

uint8_t c64_costume(uint8_t block, uint16_t offset, uint16_t length)
{
  uint8_t s0 = MAP_MMU(SLOT_DATA0) & 0x3F, s1 = MAP_MMU(SLOT_DATA1) & 0x3F;
  uint8_t c64;

  MAP_MMU(SLOT_DATA0) = block;
  MAP_MMU(SLOT_DATA1) = block + 1;
  out = OUT + offset;
  c64 = out[5] == 0x57;                 /* (a DOS one is still XOR $FF: $A7) */
  if (c64) {
    uint16_t size = (uint16_t)(out[0] | ((uint16_t)out[1] << 8)) + 5;
    uint8_t *to = out + length;
    const uint8_t *from = out + size;
    uint16_t i;
    for (i = 0; i < size; ++i) *--to = *--from;
    src = to;
    for (i = 1; i < 4; ++i) colour[i] = (uint8_t)(to[size - 6 + i] << 4);
    colour[0] = 0;
    shift_x = (int8_t)to[size - 2];
    shift_y = (int8_t)to[size - 1];
    convert();
  }
  MAP_MMU(SLOT_DATA0) = s0;
  MAP_MMU(SLOT_DATA1) = s1;
  return c64;
}
