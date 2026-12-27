/* SPUTM-CoCo - Monkey Island's costumes' own memory
 *
 * The resource heap is 64K and can't grow (resource.c counts its pages in a
 * byte), and a big room with two actors' costumes can need more. So costumes
 * have 16K of their own (memmap.h: BLK_COSTUME_AREA), taken from blocks the
 * sounds had; one that doesn't fit here goes in the heap as before. A page
 * here is numbered from COSTUME_PAGE_FIRST, so map_ds_resource maps it like
 * a heap page.
 *
 * The two tables are in this file's bank: nothing outside reads them.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */
#include <string.h>
#include "costume_heap.h"
#include "memmap.h"
#include "util.h"

/* Entry p of the tables below is this page (memmap.h: the sampler's last 32
 * are in another block), and back */
static res_page_t page_of(uint8_t p)
{
#ifdef COSTUME_MORE_SKIP
  if (p >= 64) return COSTUME_PAGE_FIRST + COSTUME_MORE_SKIP + p;
#endif
  return COSTUME_PAGE_FIRST + p;
}

static uint8_t entry_of(res_page_t page)
{
  uint8_t p = (uint8_t)(page - COSTUME_PAGE_FIRST);
#ifdef COSTUME_MORE_SKIP
  if (p >= 64) p -= COSTUME_MORE_SKIP;
#endif
  return p;
}

static uint8_t owner[COSTUME_AREA_PAGES];  /* the costume in a page, 0 free */
static uint8_t use[COSTUME_AREA_PAGES];    /* RES_ACTIVE_MASK, RES_LOCKED_MASK */

void cost_init(void)
{
  memset(owner, 0, sizeof owner);
  memset(use, 0, sizeof use);
}

res_page_t cost_find(uint8_t id)
{
  uint8_t p;
  for (p = 0; p < COSTUME_AREA_PAGES; ++p) {
    if (owner[p] == id) {
      return page_of(p);
    }
  }
  return COST_NONE;
}

/* `flag` on or off for every page of costume `id` */
static void mark(uint8_t id, uint8_t flag, uint8_t on)
{
  uint8_t p;
  for (p = 0; p < COSTUME_AREA_PAGES; ++p) {
    if (owner[p] == id) {
      if (on) use[p] |= flag;
      else use[p] &= (uint8_t)~flag;
    }
  }
}

static void evict(uint8_t id)
{
  uint8_t p;
  for (p = 0; p < COSTUME_AREA_PAGES; ++p) {
    if (owner[p] == id) {
      owner[p] = 0;
      use[p] = 0;
    }
  }
}

/* the first run of pages that are free, or may be freed */
res_page_t cost_alloc(uint8_t id, uint8_t pages, uint8_t may)
{
  uint8_t p, q, run = 0, n = COSTUME_AREA_PAGES;
  uint8_t keep = may == COST_UNLOCKED ? (RES_ACTIVE_MASK | RES_LOCKED_MASK)
                                      : RES_ACTIVE_MASK;
  p = 0;
#ifdef COSTUME_MORE_SKIP
  /* one that fits the last 8K goes there first: the 16K for the long ones */
  if (pages <= COSTUME_AREA_PAGES - 64) p = 64;
#endif
  for (; n; --n, ++p) {
#ifdef COSTUME_MORE_SKIP
    if (p == COSTUME_AREA_PAGES) p = 0;
    if (!(p & 63)) run = 0;            /* (the two aren't next to each other) */
#endif
    if (owner[p] && (may == COST_FREE || (use[p] & keep))) {
      run = 0;
      continue;
    }
    if (++run == pages) {
      p = (uint8_t)(p + 1 - pages);
      for (q = p; q < (uint8_t)(p + pages); ++q) {
        if (owner[q]) {
          evict(owner[q]);             /* (all of it) */
        }
        owner[q] = id;
      }
      return page_of(p);
    }
  }
  return COST_NONE;
}

void res_activate_costume(res_page_t page)
{
  if (page < 256) {
    res_activate_slot((uint8_t)page);
  }
  else {
    mark(owner[entry_of(page)], RES_ACTIVE_MASK, 1);
  }
}

void res_deactivate_costume(res_page_t page)
{
  if (page < 256) {
    res_deactivate_slot((uint8_t)page);
  }
  else {
    mark(owner[entry_of(page)], RES_ACTIVE_MASK, 0);
  }
}

void cost_lock(uint8_t id, uint8_t on)
{
  mark(id, RES_LOCKED_MASK, on);
}

void cost_release_all(void)
{
  memset(use, 0, sizeof use);
}

uint8_t cost_locked(uint16_t *list, uint8_t max)
{
  uint8_t p, last = 0, n = 0;
  for (p = 0; p < COSTUME_AREA_PAGES; ++p) {
    if ((use[p] & RES_LOCKED_MASK) && owner[p] != last && n < max) {
      last = owner[p];
      *list++ = make16(last, RES_TYPE_COSTUME);   /* (as resource.c does) */
      ++n;
    }
  }
  return n;
}
