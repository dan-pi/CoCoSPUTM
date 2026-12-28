/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* input.c's start, for the games with the Hi-Res mouse: in a bank, as the
 * memory that is always mapped is full. */
#include "input.h"
#include "platform.h"
#include "gime.h"

extern uint8_t centre_x, centre_y;    /* (input.c) */

/* (the rest is zero, as main() leaves it) */
void input_init(void)
{
  input_cursor_x = 160;
  input_cursor_y = 100;
  input_override_key = 0x1b;
  input_cursor_enabled = 1;
  input_device = INPUT_DEVICE_MOUSE;  /* (@: a joystick, and the Hi-Res interface) */
  centre_x = centre_y = 0xFF;         /* (NO_CENTRE) */
  PIA1_CB &= ~0x08;                   /* sound output off until a sound plays */
}
