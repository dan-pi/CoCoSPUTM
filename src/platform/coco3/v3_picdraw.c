/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Picture verbs on the screen (see v3_picverbs.h). */
#include "memmap.h"
#include "v3_picverbs.h"
#include "v3_native_strip.h"
#include "map.h"
#include "v3_picverbs_data.h"

/* a word as the game's data has it, low byte first */
static uint16_t le(const uint8_t *p)
{
  return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

/* Put verb `v`'s picture (or black, if clear) on screen b. */
static void pv_blit(const struct picverb *v, uint8_t b, uint8_t clear)
{
  const uint8_t *image = (const uint8_t *)(0xA000u + (v->data & 0x1FFF));
  const uint8_t *src;
  uint8_t screen = b ? BLK_SCREEN_B : BLK_SCREEN_A;
#if SPLIT_SCROLL
  gfx_picture_screen(b, 1);             /* (marks the panel; text rows: no offset) */
#else
  uint8_t xoff = gfx_picture_screen(b, 1);
#endif
  uint8_t s, r, col, row;
  uint16_t at, len, size, *out;

  MAP_MMU(SLOT_DATA1) = (v->data & PV_IN_B) ? BLK_PV_B : BLK_PV_A;
  size = le(image);
  for (s = 0; s < v->w; ++s) {
    col = (uint8_t)(v->x * 4 + s * 4);
    if (col >= SCREEN_WIDTH / 2) break;
    if (!clear) {
      at = le(image + 2 + 2 * s);
      len = (uint16_t)((s + 1 < v->w
             ? le(image + 4 + 2 * s)
             : size) - at);
      v3_native_image(image + at, len, v->h, PV->scratch);
    }
    src = PV->scratch;
    for (r = 0, row = (uint8_t)(v->y * 8);
         r < v->h && row < SCREEN_HEIGHT; ++r, ++row) {
      MAP_MMU(SLOT_DATA0) = (uint8_t)(screen + (row >> 5));
#if SPLIT_SCROLL
      out = (uint16_t *)(0x8000u + ((uint16_t)(row & 31) << 8) + col);   /* (below the picture) */
#else
      out = (uint16_t *)(0x8000u + ((uint16_t)(row & 31) << 8) + xoff + col);
#endif
      if (clear) {
        out[0] = 0;
        out[1] = 0;
      }
      else {
        out[0] = ((const uint16_t *)src)[0];
        out[1] = ((const uint16_t *)src)[1];
        src += 4;
      }
    }
  }
}

/* Take off the pictures that no longer show, then draw those that do (verbs
 * share places, so all the clearing comes first). As in the original, one going
 * off wipes its place, and what else was there stays away until its script
 * puts it there again: Loom leaves the glowing notes' pictures on under the
 * distaff's. */
static void pv_draw(uint8_t shown)
{
  struct picverb *v, *end = PV->v + PV_IDS;
  uint8_t b, pass, on;
  for (pass = 0; pass < 2; ++pass) {
    for (v = PV->v; v != end; ++v) {
      on = shown && (v->flags & PV_PRESENT) && v->state && !(v->flags & PV_GONE);
      if (pass ? !on : (on || !(v->flags & PV_DRAWN))) continue;
#ifdef V3_FONTS
      /* Only what changed: the staff takes a second, and text put over a
       * picture (Loom's names of things) would go. */
      if (pass && (v->flags & (PV_DRAWN | PV_REDO)) == PV_DRAWN) continue;
      if (!pass) for (struct picverb *o = PV->v; o != end; ++o) {
        if (o->x < v->x + v->w && v->x < o->x + o->w &&
            o->y < v->y + (v->h >> 3) && v->y < o->y + (o->h >> 3)) {
          if (shown && o != v && !(o->flags & PV_REDO)) {
            o->flags = (uint8_t)((o->flags & ~PV_DRAWN) | PV_GONE);
          }
        }
      }
#endif
      for (b = 0; b < 2; ++b) pv_blit(v, b, (uint8_t)!pass);
      v->flags = (uint8_t)((v->flags & ~(PV_DRAWN | PV_REDO)) | (pass ? PV_DRAWN : 0));
    }
  }
}

static uint8_t pv_at(uint8_t col, uint8_t row)
{
  struct picverb *v;
  uint8_t i;
  for (i = 1; i < PV_IDS; ++i) {
    v = &PV->v[i];
    if ((v->flags & PV_PRESENT) && v->state == 1
        && col >= v->x && col < v->x + v->w
        && row >= v->y && row < v->y + (v->h >> 3)) return i;
  }
  return 0;
}

uint8_t v3_picdraw(uint8_t cmd, uint8_t id, uint16_t a, uint16_t b)
{
  uint8_t saved[MAP_DS_SAVE_SIZE];
  uint8_t result = 0;

  map_save_ds(saved);
  MAP_MMU(SLOT_DATA2) = BLK_PV_A;
  if (cmd == PV_DRAW) pv_draw((uint8_t)a);
#ifdef V3_FONTS
  else if (cmd == PV_FORGET) {
    for (id = 0; id < PV_IDS; ++id) PV->v[id].flags &= ~PV_DRAWN;
  }
#endif
  else result = pv_at((uint8_t)a, (uint8_t)b);
  map_restore_ds(saved);
  return result;
}
