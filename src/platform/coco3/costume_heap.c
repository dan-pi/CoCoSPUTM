/* SPUTM-CoCo - Monkey Island's and Loom's costumes' own memory
 *
 * The resource heap is 64K and can't grow (resource.c counts its pages in a
 * byte), and a big room with two actors' costumes can need more. So costumes
 * have 16K of their own (memmap.h: BLK_COSTUME_AREA), taken from blocks the
 * sounds had; one that doesn't fit here goes in the heap as before. A page
 * here is numbered from COSTUME_PAGE_FIRST, so map_ds_resource maps it like
 * a heap page.
 *
 * Loom's is 56K, 48K of it shared with the sounds (memmap.h).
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

static uint8_t owner[COSTUME_AREA_PAGES];  /* the costume in a page, 0 free */
static uint8_t use[COSTUME_AREA_PAGES];    /* RES_ACTIVE_MASK, RES_LOCKED_MASK */

static void evict(uint8_t id);

#ifdef GAME_LOOM
/* sound_coco.c: is that block's sound playing; forget what is loaded there */
uint8_t sound_coco_block_playing(uint8_t block);
void sound_coco_release_block(uint8_t block);
void diskio_cache_drop_block(uint8_t block);
#define LENDABLE BLK_SOUND_COUNT        /* its first blocks */
static uint8_t playing[COSTUME_AREA_PAGES >> 5];  /* is a sound there? */
#define IS_LENT(p) playing[(p) >> 5]

/* `n` blocks from `first` for a sound: 0 if a costume being shown is there */
uint8_t cost_lend(uint8_t first, uint8_t n)
{
  uint8_t p, from = (uint8_t)(first << 5), to = (uint8_t)((first + n) << 5);
  for (p = from; p < to; ++p) {
    if (use[p] & RES_ACTIVE_MASK) return 0;
  }
  for (p = from; p < to; ++p) {
    if (owner[p]) evict(owner[p]);
  }
  return 1;
}

/* is there a costume in that block (for the file cache) */
uint8_t cost_in_block(uint8_t block)
{
  uint8_t p = (uint8_t)((block - BLK_COSTUME_AREA) << 5), n = 32;
  do {
    if (owner[p]) return 1;
    ++p;
  } while (--n);
  return 0;
}
#elif !defined(GAME_PASS)
/* The sounds' second block is the first here, and a tune over 16K goes on
 * into the next (sound_coco.c, whose blocks are numbered from one before). */
uint8_t sound_coco_end(void);           /* past the last block playing */
void    sound_coco_forget_from(uint8_t block);
static uint8_t sounds;                  /* pages here that sounds have */
#define IS_LENT(p) ((p) < sounds)

/* The first `blocks` for a sound: 0 if a costume being shown is there */
uint8_t cost_lend(uint8_t blocks)
{
  uint8_t p, to = (uint8_t)(blocks << 5);
  for (p = 0; p < to; ++p) {
    if (use[p] & RES_ACTIVE_MASK) return 0;
  }
  for (p = 0; p < to; ++p) {
    if (owner[p]) evict(owner[p]);
  }
  return 1;
}
#else
#define IS_LENT(p) 0
#endif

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
      return COSTUME_PAGE_FIRST + p;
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

#if !defined(GAME_LOOM) && !defined(GAME_PASS)
/* may costume pages p to p + n - 1 be used? */
static uint8_t fits(uint8_t p, uint8_t n, uint8_t may, uint8_t keep)
{
  for (; n; ++p, --n) {
    if (owner[p] && (may == COST_FREE || (use[p] & keep) || IS_LENT(p))) return 0;
  }
  return 1;
}

/* Guybrush, who is nearly always there, has the far end, and the small ones
 * are put next to him from there down: in the middle they would leave no room
 * for another large one (Herman Toothrot, 45 pages, on Monkey Island). */
#define EGO_AT     (COSTUME_AREA_PAGES - 38)
#define SMALL      12
#endif

/* the first run of pages that are free, or may be freed */
res_page_t cost_alloc(uint8_t id, uint8_t pages, uint8_t may)
{
  uint8_t p, q, run = 0;
#if !defined(GAME_LOOM) && !defined(GAME_PASS)
  uint8_t all = 0;
#endif
  uint8_t keep = may == COST_UNLOCKED ? (RES_ACTIVE_MASK | RES_LOCKED_MASK)
                                      : RES_ACTIVE_MASK;
#ifdef GAME_LOOM
  for (p = 0; p < LENDABLE; ++p) {
    playing[p] = sound_coco_block_playing((uint8_t)(BLK_COSTUME_AREA + p));
  }
  /* from the top, away from the sounds */
  for (p = COSTUME_AREA_PAGES; p-- != 0; ) {
    if (IS_LENT(p) || (owner[p] && (may == COST_FREE || (use[p] & keep)))) {
      run = 0;
      continue;
    }
    if (++run == pages) {
      for (q = p; q < (uint8_t)(p + pages); ++q) {
        if (owner[q]) {
          evict(owner[q]);             /* (all of it) */
        }
        owner[q] = id;
        if ((q & 31) == 0 || q == p) {
          sound_coco_release_block((uint8_t)(BLK_COSTUME_AREA + (q >> 5)));
          diskio_cache_drop_block((uint8_t)(BLK_COSTUME_AREA + (q >> 5)));
        }
      }
      return COSTUME_PAGE_FIRST + p;
    }
  }
#else
#ifndef GAME_PASS
  sounds = sound_coco_end();
  sounds = sounds < 2 ? 0 : (uint8_t)((sounds - 1) << 5);
  p = 0xff;
  if (id == 1) {
    p = (uint8_t)(COSTUME_AREA_PAGES - pages);
    if (!fits(p, pages, may, keep)) p = 0xff;
  }
  else if (pages <= SMALL) {
    for (p = (uint8_t)(EGO_AT - pages); p >= COSTUME_SHARED && !fits(p, pages, may, keep); --p) { }
    if (p < COSTUME_SHARED) p = 0xff;
  }
  if (p == 0xff) p = COSTUME_SHARED;
again:
#else
  p = 0;
#endif
  for (; p < COSTUME_AREA_PAGES; ++p) {
    if (owner[p] && (may == COST_FREE || (use[p] & keep) || IS_LENT(p))) {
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
#ifndef GAME_PASS
      if (p < COSTUME_SHARED) sound_coco_forget_from((uint8_t)((p >> 5) + 1));
#endif
      return COSTUME_PAGE_FIRST + p;
    }
  }
#ifndef GAME_PASS
  if (may != COST_FREE && !all) {      /* the shared block too */
    all = 1;
    p = run = 0;
    goto again;
  }
#endif
#endif
  return COST_NONE;
}

void res_activate_costume(res_page_t page)
{
  if (page < 256) {
    res_activate_slot((uint8_t)page);
  }
  else {
    mark(owner[(uint8_t)(page - COSTUME_PAGE_FIRST)], RES_ACTIVE_MASK, 1);
  }
}

void res_deactivate_costume(res_page_t page)
{
  if (page < 256) {
    res_deactivate_slot((uint8_t)page);
  }
  else {
    mark(owner[(uint8_t)(page - COSTUME_PAGE_FIRST)], RES_ACTIVE_MASK, 0);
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

extern uint8_t page_res_type[];          /* resource.c */

/* The lowest run of num_pages past the first 32 (or, `top`, the highest)
 * that is free or holds only what nothing uses or locks: its first page, or
 * 0. */
uint8_t end_run(uint8_t num_pages, uint8_t top)
{
  uint8_t i = top ? 255 : 32, run = 0, t;
  do {
    t = page_res_type[i];
    if (t == RES_TYPE_NONE || !(t & (RES_ACTIVE_MASK | RES_LOCKED_MASK))) {
      if (++run == num_pages) {
        return top ? i : (uint8_t)(i + 1 - num_pages);
      }
    }
    else {
      run = 0;
    }
    i = top ? (uint8_t)(i - 1) : (uint8_t)(i + 1);
  } while (i != (uint8_t)(top ? 31 : 0));
  return 0;
}
