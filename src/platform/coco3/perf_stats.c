/* SPUTM-CoCo - PERF_STATS: a debug build's frame-rate counters
 *
 * Every game cycle the main loop (engine_coco.c) reports how many vsyncs it
 * took; every 64 cycles the top line shows how many took 1, 2, 3, 4 and 5 or more, the
 * longest, and the script opcodes run a cycle (script.c). 60 / the vsyncs a cycle takes
 * is the update rate; a long "M" is a load or a stall.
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
void perf_report(void);   /* perf_show.c */

/* each game cycle's length in vsyncs, from irq_wait_for_jiffy_timer */
void perf_cycle(uint8_t elapsed)
{
  ++perf_hist[elapsed > 5 ? 5 : elapsed];
  if (elapsed > perf_max) perf_max = elapsed;
  if (++perf_n == 64) perf_report();
}
#endif
