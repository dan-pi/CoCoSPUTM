/* CoCoSCUM - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Diecom's The Rat Graphics Mouse on the right joystick port.
 *
 * Each axis encodes 2-bit Gray code (00, 01, 11, 10) as four analog voltage
 * levels (~15, 24, 42, 33 in 0-63 DAC units). Kept in its own file so banked
 * builds can place it out of the tight fixed-code window. */

#include "input.h"

#define RAT_STEP  2
#define NO_PHASE  0xFF

uint8_t input_read_axis(uint8_t vertical);

static uint8_t prev_phase[2] = { NO_PHASE, NO_PHASE };

uint8_t rat_update(int16_t *x, int16_t *y)
{
  uint8_t axis, raw, p, d, moved = 0;
  if (input_analog_x == NO_PHASE) {
    prev_phase[0] = NO_PHASE;
    prev_phase[1] = NO_PHASE;
  }
  for (axis = 0; axis < 2; ++axis) {
    raw = input_read_axis(axis);
    if (axis) input_analog_y = raw;
    else input_analog_x = raw;
    p = 0;
    if (raw >= 20) ++p;
    if (raw >= 29) ++p;
    if (raw >= 38) ++p;
    p ^= (p >> 1);
    d = prev_phase[axis];
    prev_phase[axis] = p;
    if (d != NO_PHASE) {
      d = (uint8_t)((p - d) & 3);
      if (d == 1) {
        *(axis ? y : x) += RAT_STEP;
        moved = 1;
      }
      else if (d == 3) {
        *(axis ? y : x) -= RAT_STEP;
        moved = 1;
      }
    }
  }
  return moved;
}
