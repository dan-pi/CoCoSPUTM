/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Included where page_res_type can be read: costume_heap.c, or resource.c. */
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
