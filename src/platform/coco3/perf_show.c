/* SPUTM-CoCo - PERF_STATS: the counters on the top line (the counting is in perf_stats.c)
 *
 * Every 64 game cycles: duration histogram (0, 1, 2, 3, 4, 5+ physical
 * vsyncs), F screen flips/second, C cycles/second, M longest cycle in vsyncs.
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
extern uint16_t perf_vsync_total;
extern uint8_t perf_flips;

static char *perf_count(char *d, uint8_t v)       /* at most 64 */
{
  uint8_t tens = 0;
  while (v >= 10) { v -= 10; ++tens; }
  *d++ = (char)('0' + tens);
  *d++ = (char)('0' + v);
  return d;
}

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
  uint8_t i, hz = (uint8_t)(video_50hz ? 50 : 60);
  uint16_t rate;
  for (i = 0; i < 6; ++i) {
    *d++ = (char)('0' + i);
    *d++ = ':';                       /* (5: five or more) */
    d = perf_count(d, perf_hist[i]);
  }
  *d++ = ' '; *d++ = 'F';
  rate = perf_vsync_total ? (uint16_t)perf_flips * hz / perf_vsync_total : 0;
  d = perf_num(d, (uint8_t)(rate > 255 ? 255 : rate));
  *d++ = ' '; *d++ = 'C';
  rate = perf_vsync_total ? (uint16_t)64 * hz / perf_vsync_total : 0;
  d = perf_num(d, (uint8_t)(rate > 255 ? 255 : rate));
  *d++ = ' '; *d++ = 'M'; d = perf_num(d, perf_max);
  *d = 0;
  text_draw(BLK_SCREEN_A, 0, 0, msg, 15, 4);
  text_draw(BLK_SCREEN_B, 0, 0, msg, 15, 4);
  for (i = 0; i < 6; ++i) perf_hist[i] = 0;
  perf_max = perf_n = 0;
  perf_ops = 0;
  perf_vsync_total = 0;
}

#endif
