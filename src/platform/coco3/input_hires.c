/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* The Color Mouse (or a joystick) through Tandy's Hi-Res Joystick Interface
 * (26-3028), in the right port and the cassette port.
 *
 * The interface makes a ramp when the cassette output goes low, and how long
 * the ramp takes to pass the mouse's voltage is where the mouse is. Counting
 * that (hires_sample, input_asm.asm) takes up to 7 ms with nothing else
 * running, so it is done from the interrupt at the picture's first row: until
 * its last one nothing is due. One axis a frame. (That interrupt comes only
 * when the picture is scrolled. Else it is done here, in the frame's.)
 *
 * What an axis reads from end to end depends on the interface, the mouse and
 * the CPU, so the range is learnt: narrow at first, and wider with each new
 * extreme. A sweep to the edges of its travel settles it. */

#include "input.h"
#include "platform.h"

#if defined(GAME_LOOM) || defined(GAME_PASS)   /* (else in sound_firq.asm: the data is full) */
uint8_t  hires_want;                  /* 2: read, please, 3: the vertical one; 0: done */
uint16_t hires_count;                 /* (in its low 10 bits) */
struct hires_axis hires[2] = { { 160, 480, 0 }, { 160, 480, 0 } };   /* horizontal, vertical */
#endif

#define NONE      20                  /* below: no interface, or no mouse in it */
static uint8_t still = 60;            /* frames without a move */
static uint8_t axis;                  /* asked for last */

/* Each frame: 1 if the mouse has moved (hires[].at is new), and asks for the
 * other axis. While the mouse lies still it is read one frame in four: the
 * port shares its selector with the sound that comes from a cartridge. */
uint8_t hires_step(void)
{
  struct hires_axis *q = hires + axis;
  uint16_t c;
  if (hires_want) {                   /* no split this frame (a still picture): it's safe now */
    asm { orcc #$40 }
    hires_sample();
  }
  c = hires_count & 0x3FF;
  hires_count = 0;
  if (c >= NONE) {
    if (c < q->least) q->least = c;
    if (c > q->most) q->most = c;
    /* (320 = 40 x 8 and 200 = 25 x 8: it stays in 16 bits) */
    c = (uint16_t)((c - q->least) * (axis ? 25u : 40u)) / ((q->most - q->least) >> 3);
    if ((uint16_t)(c + 1 - q->at) > 2) {
      q->at = c;
      still = 0;
    }
  }
  if (++still == 64) still = 60;
  if (still <= 60) {
    axis ^= 1;
    hires_want = axis | 2;
  }
  return still == 1;
}
