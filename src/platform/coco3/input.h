/* CoCoSCUM - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* keyboard, joystick and mouse input
 *
 * Same interface as MEGASPUTM's src/input.h: a cursor position, a button
 * state and one pending key code, updated 60 times a second from the vsync
 * interrupt.
 *
 * Pointing devices go in the right joystick port:
 * (the joystick to begin with; the @ key cycles through Color Mouse,
 * Hi-Res mouse and The Rat Mouse)
 *   - INPUT_DEVICE_JOYSTICK: a self-centring joystick moves the cursor at a
 *     speed set by how far it is pushed.
 *   - INPUT_DEVICE_MOUSE: the Tandy Color Mouse reports an absolute position
 *     (0-63 per axis), mapped onto the 320x200 screen.
 *   - INPUT_DEVICE_HIRES: the same mouse through Tandy's Hi-Res Joystick
 *     Interface, to the pixel (input_hires.c; the v3 and v4 games).
 *   - INPUT_DEVICE_RAT: Diecom's The Rat Graphics Mouse, encoding 2-bit Gray
 *     quadrature per axis as four analog voltage steps (15, 24, 42, 33).
 * The arrow keys always move the cursor too, so the game is playable from
 * the keyboard alone.
 *
 * Keys, as MEGASPUTM's engine expects them:
 *   A-Z            lower-case ASCII 'a'-'z'
 *   SPACE, ENTER   0x20, 0x0d
 *   , .            '<' and '>' (unshifted, like the MEGA65's < > keys)
 *   1-8            function keys F1-F8 (codes 1, 2, 3, 4, 5, -, -, 8);
 *                  F1 and F2 on the CoCo 3 keyboard work too
 *   0              help (0x1f, the MEGA65's HELP key)
 *   BREAK          the override key (skips cutscenes), as ESC on the MEGA65
 *   CLEAR          left button, for keyboard-only play
 *   ENTER          also the left button while the game shows the cursor
 *                  (pick an action from the keyboard); still sent as key 13,
 *                  which runs the sentence and answers the engine's prompts
 *
 * Buttons: joystick/mouse button 1 is the left button; button 2 (on
 * two-button CoCo 3 joysticks and the mouse) is the override key, as the
 * right mouse button is on the MEGA65.
 */

#ifndef SPUTM_INPUT_H
#define SPUTM_INPUT_H

#include "stdint.h"

enum {
  INPUT_BUTTON_LEFT  = 1,
  INPUT_BUTTON_RIGHT = 2
};

enum {
  INPUT_DEVICE_JOYSTICK = 0,
  INPUT_DEVICE_MOUSE    = 1,
  INPUT_DEVICE_HIRES    = 2,      /* the mouse through Tandy's Hi-Res interface */
  INPUT_DEVICE_RAT      = 3       /* Diecom's The Rat Graphics Mouse */
};

#define HOTSPOT_OFFSET_X 7
#define HOTSPOT_OFFSET_Y 7

extern uint16_t input_cursor_x;        /* 0-319 */
#define INPUT_CURSOR_X2 ((uint8_t)(input_cursor_x >> 1))   /* half x, as MEGASPUTM keeps it */
/* The restart key, and on v3 the save/load key (the CoCo's F2 and F1; v2's
 * digit keys are its function keys, 8 restart). */
#ifdef SCUMM_V3
#define KEY_SAVE     0x90
#define KEY_RESTART  0x91
#else
#define KEY_RESTART  8
#endif

extern uint8_t  input_cursor_y;        /* 0-199 */
extern uint8_t  input_click;            /* a click the game has not taken yet */
extern uint8_t  input_button_pressed;  /* INPUT_BUTTON_* bits */
extern uint8_t  input_key_pressed;     /* 0 = none; the engine clears it */

/* Set by the engine: the key code reported for BREAK / button 2
 * (MEGASPUTM's VAR_OVERRIDE_KEY), and whether the button is live
 * (MEGASPUTM's UI_FLAGS_ENABLE_CURSOR). */
extern uint8_t  input_override_key;
extern uint8_t  input_cursor_enabled;

#ifdef HIRES_MOUSE
extern uint8_t  hires_want;
extern uint16_t hires_count;
extern struct hires_axis { uint16_t least, most, at; } hires[2];
uint8_t hires_step(void);
void hires_sample(void);
#endif
extern uint8_t  input_device;          /* INPUT_DEVICE_* */

/* Raw analog readings of the right port, 0-63, from the last update. */
extern uint8_t  input_analog_x;
extern uint8_t  input_analog_y;

void input_init(void);
uint8_t rat_update(int16_t *x, int16_t *y);

/* Call once per frame, from the vsync interrupt. */
void input_update(void);

#endif
