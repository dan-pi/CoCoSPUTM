/* CoCoSCUM - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* keyboard, joystick and mouse input (see input.h)
 *
 * Hardware notes (checked against Color BASIC's JOYSTK routine at $A9E9 in
 * the CoCo 3 ROM):
 *   - Keyboard: write a column strobe to $FF02 (active low), read rows from
 *     $FF00 bits 0-6 (active low).
 *   - Joystick buttons pull $FF00 bits low whatever the strobe: right
 *     button 1 = bit 0, left button 1 = bit 1, right button 2 = bit 2,
 *     left button 2 = bit 3. They are read with no column strobed.
 *   - Analog axes: $FF01 bit 3 selects horizontal (0) / vertical (1),
 *     $FF03 bit 3 selects right (0) / left (1) port. The 6-bit DAC at
 *     $FF20 bits 7-2 is compared with the axis; $FF00 bit 7 = 1 when the
 *     axis voltage is above the DAC. $FF20 bit 1 (RS-232 out) is kept high.
 */

#include "input.h"
#include "platform.h"
#include "gime.h"

uint16_t input_cursor_x;
uint8_t  input_cursor_y;
uint8_t  input_button_pressed;
uint8_t  input_click;            /* presses the game hasn't seen yet (2: both
                                    of a double click's between two updates) */
uint8_t  input_key_pressed;
uint8_t  input_override_key;
uint8_t  input_cursor_enabled;
extern uint8_t ui_state;          /* the engine's (vm.c); test programs define it */
#ifdef SCUMM_V3
extern int8_t v3_userput;         /* v3 keeps input on/off apart from the cursor */
#define CLICKS_ON       (v3_userput > 0)
#else
#define CLICKS_ON       (ui_state & 0x10)
#endif
uint8_t  input_device;
uint8_t  input_analog_x;
uint8_t  input_analog_y;

/* Internal codes for keys that are not passed to the engine as-is. */
#define K_NONE   0x00
#define K_UP     0x80
#define K_DOWN   0x81
#define K_LEFT   0x82
#define K_RIGHT  0x83
#define K_BREAK  0x84
#define K_CLEAR  0x85
#define K_IGNORE 0x86
#define K_ALT    0x87             /* RGB / composite palette */
#define K_POINTER 0x88            /* @: joystick / Color Mouse */

/* The CoCo 3 keyboard matrix, [row][column], translated to the codes
 * MEGASPUTM's engine expects (see input.h). */
#ifdef GAME_PASS
#define K_SLASH '/'                /* the CoCo's keys (CTRL is the sampler's help) */
#else
#define K_SLASH K_IGNORE
#endif
#ifdef SCUMM_V3
/* Loom, Indy 3, Monkey Island and Passport: the digit keys are digits
 * (Indy 3's fights, the names of saved games), the CoCo's F1 is help,
 * F2 is save/load, and CTRL is restart. */
static const uint8_t key_map[7][8] = {
  /* row 0 */ { K_POINTER, 'a', 'b', 'c', 'd', 'e', 'f', 'g' },
  /* row 1 */ { 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o' },
  /* row 2 */ { 'p', 'q', 'r', 's', 't', 'u', 'v', 'w' },
  /* row 3 */ { 'x', 'y', 'z', K_UP, K_DOWN, K_LEFT, K_RIGHT, 0x20 },
  /* row 4 */ { '0', '1', '2', '3', '4', '5', '6', '7' },
  /* row 5 */ { '8', '9', K_IGNORE, '>', '<', '<', '.', K_SLASH },  /* ; (+) faster, , - slower */
  /* row 6 */ { 0x0d, K_CLEAR, K_BREAK, K_ALT, KEY_RESTART, 0x1f, KEY_SAVE, K_IGNORE }
};
#else
static const uint8_t key_map[7][8] = {
  /* row 0 */ { K_POINTER, 'a', 'b', 'c', 'd', 'e', 'f', 'g' },
  /* row 1 */ { 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o' },
  /* row 2 */ { 'p', 'q', 'r', 's', 't', 'u', 'v', 'w' },
  /* row 3 */ { 'x', 'y', 'z', K_UP, K_DOWN, K_LEFT, K_RIGHT, 0x20 },
  /* row 4 */ { 0x1f, 1, 2, 3, 4, 5, K_IGNORE, K_IGNORE },
  /* row 5 */ { 8, K_IGNORE, K_IGNORE, '>', '<', '<', '.', K_IGNORE },  /* as v3 */
  /* row 6 */ { 0x0d, KEY_RESTART, K_BREAK, K_ALT, K_CLEAR, 0x1f, 5, K_IGNORE }   /* CLEAR (Home) restart, CTRL click, F1 help, F2 save */
};
#endif

#define ARROW_SPEED     2   /* pixels per frame, as the MEGA65 joystick port */
#define JOY_DEADZONE    6   /* analog units around the centre */

static uint8_t prev_rows[8];      /* last frame's pressed rows per column */
static uint8_t prev_buttons;
static uint8_t keys_were_down;
#define CLICK_HOLD 30             /* frames a click lasts at least (half a second) */
static uint8_t was_down;          /* left button (or CLEAR, ENTER) last frame */
static uint8_t click_hold;    /* a key was down at the last scan */
static uint8_t axis_turn;
static uint8_t last_mouse_x = 0xFF;
static uint8_t last_mouse_y = 0xFF;
/* The joystick's rest position: what each axis reads first. Few sticks rest
 * at 32, and one that doesn't would creep; with nothing plugged in it is
 * whatever the port floats at. (@ twice measures it again.) */
#define NO_CENTRE 0xFF
#ifndef HIRES_MOUSE
static
#endif
uint8_t centre_x, centre_y;

/* How far a joystick's axis moves the pointer: deflection / 4. Done on
 * unsigned values with shifts: CMOC calls a slow signed-division routine
 * for `int / 4`. */
static int16_t pushed(uint8_t now, uint8_t centre)
{
  uint8_t d;
  if (centre == NO_CENTRE) return 0;
  if (now >= centre) {
    d = now - centre;
    return d > JOY_DEADZONE ? (int16_t)(d >> 2) : 0;
  }
  d = centre - now;
  return d > JOY_DEADZONE ? -(int16_t)(d >> 2) : 0;
}

static uint8_t arrows_rule;      /* the arrow keys moved the pointer last */

/* The mouse has really moved: at all, or, while the arrow keys rule, by more
 * than the unit an idle or empty port may waver. */
static uint8_t moved(uint8_t now, uint8_t last)
{
  now += arrows_rule;                 /* (-1 to 1 becomes 0 to 2) */
  now -= last;
  return now > arrows_rule + arrows_rule;
}

#ifndef HIRES_MOUSE                   /* (else in input_init.c) */
void input_init(void)
{
  uint8_t i;
  input_cursor_x = 160;
  input_cursor_y = 100;
  input_button_pressed = 0;
  input_key_pressed = 0;
  input_override_key = 0x1b;
  input_cursor_enabled = 1;
  input_device = INPUT_DEVICE_JOYSTICK;   /* (@: mouse / Hi-Res / Rat) */
  centre_x = centre_y = NO_CENTRE;
  for (i = 0; i < 8; ++i) {
    prev_rows[i] = 0;
  }
  prev_buttons = 0;
  keys_were_down = 0;
  input_analog_x = input_analog_y = 32;   /* centred until read */
  PIA1_CB &= ~0x08;        /* sound output off until a sound plays */
}
#endif

/* Reads one axis of the right port, 0-63 (input_asm.asm). Masks FIRQ and
 * mutes sound while it uses the DAC. */
uint8_t input_read_axis(uint8_t vertical);

static int16_t clamp(int16_t v, int16_t hi)
{
  if (v < 0) {
    return 0;
  }
  if (v > hi) {
    return hi;
  }
  return v;
}

void input_update(void)
{
  int16_t x = (int16_t)input_cursor_x;
  int16_t y = (int16_t)input_cursor_y;
  uint8_t buttons, button_rows;
  uint8_t col, row, rows, fresh, code;
  uint8_t col_mask, row_mask;
  uint8_t held_arrows = 0;
  uint8_t key_down_now = 0;
  uint8_t clear_held = 0;
  uint8_t enter_down = 0;

  /* Buttons first, with no column strobed. */
  PIA0_DB = 0xFF;
  button_rows = (uint8_t)(~PIA0_DA) & 0x0F;
  buttons = button_rows & 0x05;            /* right port: bits 0 and 2 */
#ifdef GAME_LOOM
  if (buttons & 0x04) buttons = 0x01;      /* Loom: either button clicks */
#endif

  /* Keyboard. Rows pulled low by a held button can't be read reliably.
   * All columns strobed at once first: with no key down (the usual case)
   * and none down last frame, the column-by-column scan is skipped. */
  PIA0_DB = 0x00;
  rows = (uint8_t)(~PIA0_DA) & 0x7F & (uint8_t)~button_rows;
  if (rows || keys_were_down) {
    keys_were_down = 0;
  /* Advance one-bit masks instead of rebuilding variable shifts in
   * the scan loops. Column/row order and active-low strobes are unchanged. */
  for (col = 0, col_mask = 1; col < 8; ++col, col_mask <<= 1) {
    PIA0_DB = (uint8_t)~col_mask;
    rows = (uint8_t)(~PIA0_DA) & 0x7F & (uint8_t)~button_rows;
    fresh = rows & (uint8_t)~prev_rows[col];
    prev_rows[col] = rows;
    if (rows) {
      keys_were_down = 1;
    }
    if (rows == 0) {
      continue;              /* the usual case; keeps the scan cheap */
    }
    for (row = 0, row_mask = 1; row < 7; ++row, row_mask <<= 1) {
      if (!(rows & row_mask)) {
        continue;
      }
      code = key_map[row][col];
      if (code == K_UP)         held_arrows |= 1;
      else if (code == K_DOWN)  held_arrows |= 2;
      else if (code == K_LEFT)  held_arrows |= 4;
      else if (code == K_RIGHT) held_arrows |= 8;
      else if (code == K_CLEAR) clear_held = 1;
      else if (code == K_ALT) {
        if (fresh & row_mask) {
          platform_toggle_composite();   /* (the game doesn't see it) */
        }
      }
      else if (code == K_POINTER) {
        if (fresh & row_mask) {
          input_device = (uint8_t)((input_device + 1) & 3);
#ifndef HIRES_MOUSE
          if (input_device == INPUT_DEVICE_HIRES) input_device = INPUT_DEVICE_RAT;
#endif
          centre_x = centre_y = last_mouse_x = last_mouse_y = input_analog_x = NO_CENTRE;
        }
      }
      else {
        if (code == 0x0d) {
          enter_down = 1;                /* a click as well as a key */
        }
        if ((fresh & row_mask) && code != K_IGNORE && !key_down_now) {
          key_down_now = (code == K_BREAK) ? input_override_key : code;
        }
      }
    }
  }
  }
  PIA0_DB = 0xFF;

  /* A button pressed or released during the scan pulls row lines low part
   * way through and looks like a key in the columns scanned after it. If
   * the buttons changed, don't trust this frame's new keys. */
  if (((uint8_t)(~PIA0_DA) & 0x0F) != button_rows) {
    key_down_now = 0;
  }

  if (key_down_now && input_key_pressed == 0) {
    input_key_pressed = key_down_now;
  }

  /* Button 2 (edge) is the override key, like the MEGA65's right button. */
  if ((buttons & 0x04) && !(prev_buttons & 0x04) && input_key_pressed == 0) {
    input_key_pressed = input_override_key;
  }
  prev_buttons = buttons;

  /* Arrow keys. */
  if (held_arrows & 1) y -= ARROW_SPEED;
  if (held_arrows & 2) y += ARROW_SPEED;
  if (held_arrows & 4) x -= ARROW_SPEED;
  if (held_arrows & 8) x += ARROW_SPEED;
  if (held_arrows) arrows_rule = 1;

  /* Not while the game shows no pointer and takes no input: the reads
   * cost time and mute the sound for a moment. */
  if ((ui_state & 0x10) || CLICKS_ON) {
    /* Analog port: one axis a frame, in turn (each read takes a successive
     * approximation through the DAC). */
#ifdef HIRES_MOUSE
    if (input_device == INPUT_DEVICE_HIRES) {
      if (hires_step()) {
        arrows_rule = 0;
        x = (int16_t)hires[0].at;
        y = (int16_t)hires[1].at;
      }
    }
    else {
#endif
    if (input_device == INPUT_DEVICE_RAT) {
      if (rat_update(&x, &y)) arrows_rule = 0;
    }
    else {
      axis_turn ^= 1;
      if (axis_turn) {
        input_analog_x = input_read_axis(0);
        if (centre_x == NO_CENTRE) centre_x = input_analog_x;
      }
      else {
        input_analog_y = input_read_axis(1);
        if (centre_y == NO_CENTRE) centre_y = input_analog_y;
      }
      if (input_device == INPUT_DEVICE_MOUSE) {
        /* Absolute: follow the mouse only when it moves, so arrows still work. */
        if (moved(input_analog_x, last_mouse_x) || moved(input_analog_y, last_mouse_y)) {
          arrows_rule = 0;
          x = (int16_t)input_analog_x * 5;                 /* 0-315 */
          y = ((int16_t)input_analog_y * 25) >> 3;         /* 0-196 */
          last_mouse_x = input_analog_x;
          last_mouse_y = input_analog_y;
        }
      }
      else {
        x += pushed(input_analog_x, centre_x);
        y += pushed(input_analog_y, centre_y);
      }
    }
#ifdef HIRES_MOUSE
    }
#endif
  }

  input_cursor_x = (uint16_t)clamp(x, 319);
#if (defined(GAME_MM) || defined(GAME_ZAK)) && !defined(SCUMM_V3)
  if (y < 16) y = 16;  /* keep pointer out of the top text band */
#endif
  input_cursor_y = (uint8_t)clamp(y, 199);

  /* As MEGASPUTM's input.c: clicks only count while the game shows the
   * cursor (ui_state's UI_FLAGS_ENABLE_CURSOR, $10), so cutscenes ignore
   * them; otherwise the last state stands. input_cursor_enabled lets the
   * test programs, which have no game, switch it off. */
  if (enter_down) {
    clear_held = 1;                  /* ENTER clicks too (see below) */
  }
  /* A click lasts at least CLICK_HOLD frames: the engine samples the
   * button once a game cycle (several frames), and a short press - or
   * ENTER, whose key it handles first - could fall between two looks. */
  if ((buttons & 0x01) || clear_held) {
    if (!was_down) {
      click_hold = CLICK_HOLD;
      /* kept until the game takes it: a game cycle can outlast the hold */
      if (input_cursor_enabled && CLICKS_ON && input_click < 2) ++input_click;
    }
    was_down = 1;
  }
  else {
    was_down = 0;
  }
  if (click_hold) {
    --click_hold;
  }
  if (input_cursor_enabled && CLICKS_ON) {
    input_button_pressed = (uint8_t)(was_down || click_hold);
  }
}
