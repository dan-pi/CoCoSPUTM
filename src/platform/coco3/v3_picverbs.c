/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "v3_picverbs.h"
#include "v3_lfl_banked.h"
#include "diskio.h"
#include "error.h"
#include "util_coco.h"
#include "map.h"
#include "v3_picverbs_data.h"

extern uint8_t room_res_slot;

static void pv_reset(void)
{
  uint16_t i;
  uint8_t *p = (uint8_t *)PV;
  for (i = 0; i < sizeof(struct pv_store); ++i) p[i] = 0;
  PV->used[0] = PV_DATA;
  PV->used[1] = PV_B_FIRST;
}

/* `len` bytes at `at` in the current room's resource. */
static void room_read(uint16_t at, uint8_t *dst, uint16_t len)
{
  uint8_t block = (uint8_t)(BLK_HEAP_FIRST + (room_res_slot >> 5) + (at >> 13));
  uint16_t off = (uint16_t)((uint16_t)(room_res_slot & 31) << 8) + (at & 0x1FFF);
  if (off >= 0x2000) {
    off -= 0x2000;
    ++block;
  }
  v3_lfl_copy(block, off, dst, len);
}

/* a word as the game's data has it, low byte first */
static uint16_t le(const uint8_t *p)
{
  return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

/* Copy the image of object `obj` of the current room for verb `v`. */
static uint8_t pv_image(struct picverb *v, uint16_t obj)
{
  uint8_t h[16];
  uint8_t i, n, k;
  uint16_t image, code, size;

  room_read(20, &n, 1);
  for (i = 0; i < n; ++i) {
    room_read((uint16_t)(29 + 2 * n + 2 * i), h, 2);
    code = le(h);
    room_read(code, h, 16);
    if (le(h + 4) == obj) break;
  }
  if (i == n) return 0;
  v->w = h[9];
  v->h = h[15] & 0xF8;
  if (v->h > PV_SCRATCH / 4) v->h = PV_SCRATCH / 4;
  room_read((uint16_t)(29 + 2 * i), h, 2);
  image = (uint16_t)(((uint16_t)h[0] << 8) | h[1]);
  if (!image) return 0;
  room_read(image, h, 2);
  size = le(h);
  if (size > v->cap) {                      /* (a room run again reuses it) */
    v->cap = v->cap ? (uint16_t)PV_BIG : size;        /* (one that changes: once more is enough) */
    for (k = 0; k < 2 && v->cap > PV_END - PV->used[k]; ++k) {
    }
    if (k == 2) fatal_error(ERR_OUT_OF_HEAP_MEMORY);
    v->data = k ? (PV->used[1] | PV_IN_B) : PV->used[0];
    PV->used[k] += v->cap;
  }
  MAP_MMU(SLOT_DATA1) = (v->data & PV_IN_B) ? BLK_PV_B : BLK_PV_A;
  room_read(image, (uint8_t *)(0xA000u + (v->data & 0x1FFF)), size);
  v->flags = (uint8_t)((v->flags | PV_PRESENT | PV_REDO) & ~PV_GONE);
  return 1;
}

static void pv_save_restore(uint8_t sub, uint8_t first, uint8_t last, uint8_t saveid)
{
  struct picverb *v;
  for (; first <= last && first < PV_IDS; ++first) {
    v = &PV->v[first];
    if (!(v->flags & PV_PRESENT)) continue;
    if (sub == 1) {
      if (!v->saveid && saveid) {
        v->saveid = saveid;
        v->sstate = v->state;
        v->state = 0;
      }
    }
    else if (v->saveid == saveid) {
      if (sub == 2) {
        v->saveid = 0;
        v->state = v->sstate;
      }
      else {
        v->flags &= ~PV_PRESENT;
      }
    }
  }
}

/* The table, then each block's images, to or from a saved game. */
static void pv_stream(uint8_t load)
{
  uint8_t k;
  uint16_t from, n;
  if (load) diskio_read((uint8_t *)PV, sizeof(struct pv_store));
  else      diskio_write((uint8_t __huge *)PV, sizeof(struct pv_store));
  for (k = 0; k < 2; ++k) {
    from = k ? PV_B_FIRST : PV_DATA;
    n = PV->used[k] - from;
    MAP_MMU(SLOT_DATA1) = k ? BLK_PV_B : BLK_PV_A;
    if (load) diskio_read((uint8_t *)(0xA000u + from), n);
    else      diskio_write((uint8_t __huge *)(0xA000u + from), n);
  }
}

uint8_t v3_picverb(uint8_t cmd, uint8_t id, uint16_t a, uint16_t b)
{
  uint8_t saved[MAP_DS_SAVE_SIZE];
  uint8_t result = 0;
  struct picverb *v;

  map_save_ds(saved);
  MAP_MMU(SLOT_DATA2) = BLK_PV_A;
  v = &PV->v[id & (PV_IDS - 1)];
  switch (cmd) {
  case PV_RESET:
    pv_reset();
    break;
  case PV_IMAGE:
    if (id < PV_IDS && (b != PV_KEEP || (v->flags & PV_PRESENT)) && pv_image(v, a)) {
      if (b != PV_KEEP) {
        v->x = (uint8_t)b;
        v->y = (uint8_t)(b >> 8);
        v->state = 0;
        v->saveid = 0;
      }
      result = 1;
    }
    break;
  case PV_STATE:
    if (id < PV_IDS) {
      if (a) {                              /* over what was in its place */
        struct picverb *o;
        for (o = PV->v; o != PV->v + PV_IDS; ++o) {
          if (o->x == v->x && o->y == v->y && (o->flags & PV_PRESENT) && o->state) {
            o->flags = (uint8_t)((o->flags & ~(PV_DRAWN | PV_REDO)) | PV_GONE);
          }
        }
        v->flags = (uint8_t)((v->flags & ~PV_GONE) | PV_REDO);
      }
      v->state = (uint8_t)a;
    }
    break;
  case PV_POS:
    if (id < PV_IDS) {
      v->x = (uint8_t)a;
      v->y = (uint8_t)b;
    }
    break;
  case PV_DELETE:
    if (id < PV_IDS) v->flags &= ~PV_PRESENT;
    break;
  case PV_SAVERESTORE:
    pv_save_restore(id, (uint8_t)a, (uint8_t)(a >> 8), (uint8_t)b);
    break;
  case PV_SAVE:
    pv_stream(0);
    break;
  case PV_LOAD:
    pv_stream(1);
    break;
  }
  map_restore_ds(saved);
  return result;
}
