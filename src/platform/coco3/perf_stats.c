/* SPUTM-CoCo - PERF_STATS: a debug build's frame-rate counters
 *
 * Every 64 game cycles the top line reports physical-vsync durations, actual
 * screen flips per second, cycles per second, and the longest cycle.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */
#ifdef PERF_STATS
#include "platform.h"
#include "memmap.h"
#include "map.h"
#include "room.h"
#include "gfx.h"

void gfx_cursor_hide(void);

uint8_t perf_hist[6], perf_max, perf_n;
uint16_t perf_ops;
uint16_t perf_vsync_total;
uint8_t perf_flips;
extern volatile uint8_t perf_flip_counter;
static uint8_t perf_last_flip;
void perf_report(void);   /* perf_show.c */

void perf_begin(void)
{
  perf_last_flip = perf_flip_counter;
}

/* Called once per completed game cycle, with physical vsyncs elapsed. */
void perf_cycle(uint16_t elapsed)
{
  ++perf_hist[elapsed > 5 ? 5 : elapsed];
  if (elapsed > perf_max) perf_max = (uint8_t)(elapsed > 255 ? 255 : elapsed);
  if (elapsed > (uint16_t)(0xffffu - perf_vsync_total)) perf_vsync_total = 0xffffu;
  else perf_vsync_total += elapsed;
  if (++perf_n == 64) {
    uint8_t now = perf_flip_counter;
    perf_flips = (uint8_t)(now - perf_last_flip);
    perf_last_flip = now;
    perf_report();
  }
}
#endif
