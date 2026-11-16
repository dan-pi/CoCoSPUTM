/* SPUTM-CoCo - PERF_STATS: the counters on the top line (the counting is in perf_stats.c)
 *
 * Every game cycle the main loop (engine_coco.c) reports how many vsyncs it
 * took; every 64 cycles the top line shows how many took 1, 2, 3, 4 and 5+, the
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


extern uint8_t perf_hist[6], perf_max, perf_n;
extern uint16_t perf_ops;

static char *perf_num(char *d, uint8_t v)         /* always 3 digits */
{
  uint8_t c;
  for (c = 0; v >= 100; ++c) v -= 100;
  *d++ = (char)('0' + c);
  for (c = 0; v >= 10; ++c) v -= 10;
  *d++ = (char)('0' + c);
  *d++ = (char)('0' + v);
  return d;
}

void perf_report(void)
{
  char msg[41], *d = msg;
  uint8_t i;
  for (i = 1; i < 6; ++i) {
    *d++ = (char)('0' + i);
    *d++ = ':';                       /* (5: five or more) */
    d = perf_num(d, perf_hist[i]);
    *d++ = ' ';
  }
  *d++ = 'M'; d = perf_num(d, perf_max);
  *d++ = ' '; *d++ = 'O'; d = perf_num(d, (uint8_t)(perf_ops >> 6));   /* opcodes a cycle */
  *d = 0;
  text_draw(BLK_SCREEN_A, 0, 0, msg, 15, 4);
  text_draw(BLK_SCREEN_B, 0, 0, msg, 15, 4);
  for (i = 0; i < 6; ++i) perf_hist[i] = 0;
  perf_max = perf_n = 0;
  perf_ops = 0;
}

#endif
