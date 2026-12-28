/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Monkey Island's F1 menu: save, load and restart.
 *
 * The game's scripts have none (MI1's menu was the interpreter's, as in
 * ScummVM's showMainMenu), so this is the port's, on the top text row with the
 * game standing still.  Slots 1-9.  In bank 5 with the saved game's other
 * parts; its strings are too, so a line is copied to the stack to be shown.
 */
#include <stdint.h>
#include <string.h>
#include "vm.h"
#include "gfx.h"
#include "input.h"
#include "save_v3.h"

#define ROW_CHARS 40

static void show(const char *text)
{
  char line[ROW_CHARS + 1];
  uint8_t i;

  for (i = 0; i < ROW_CHARS; ++i) {
    line[i] = *text ? *text++ : ' ';
  }
  line[ROW_CHARS] = 0;     /* (no clear first: the spaces must cover the last) */
  gfx_print_interface_text(0, 0, line, 0x8F);
}

/* The next key, letters in lower case. */
static uint8_t get_key(void)
{
  uint8_t k;

  do {
    script_watchdog = WATCHDOG_TIMEOUT;
    k = input_key_pressed;
  } while (!k);
  input_key_pressed = 0;
  return (uint8_t)(k | 0x20);
}

/* The slot picked (1-9), or 0; the digits of the games there are shown. */
static uint8_t pick(uint8_t load)
{
  char line[ROW_CHARS + 1];
  uint8_t slot, k;

  strcpy(line, load ? "Load which (1-9)?  Saved: "
                    : "Save as (1-9)?     Used: ");
  k = (uint8_t)strlen(line);
  for (slot = 1; slot <= 9; ++slot) {
    line[k++] = vm_savegame_exists(slot) ? (char)('0' + slot) : '-';
  }
  line[k] = 0;
  show(line);
  k = get_key();
  return k >= '1' && k <= '9' ? (uint8_t)(k - '0') : (uint8_t)0;
}

/* (a load can't rebuild an inventory script, so no save while one runs) */
static uint8_t can_save(void)
{
  uint8_t i;

  for (i = 0; i < NUM_SCRIPT_SLOTS; ++i) {
    if ((vm_state.proc_state[i] & 7) != PROC_STATE_FREE &&
        (vm_state.proc_type[i] & PROC_TYPE_INVENTORY)) {
      return 0;
    }
  }
  return 1;
}

static void message(const char *text)
{
  show(text);
  get_key();
}

static void menu(void)
{
  uint8_t slot, k;

  show("S:save  L:load  R:restart  other:back");
  k = get_key();
  if (k == 's') {
    if (!can_save()) {
      message("Can't save just now. Press a key.");
      return;
    }
    slot = pick(0);
    if (!slot) {
      return;
    }
    if (vm_savegame_exists(slot)) {
      show("Write over that game? (y/n)");
      if (get_key() != 'y') {
        return;
      }
    }
    show("Saving...");
    vm_save_game(slot);
    message("Saved. Press a key.");
  }
  else if (k == 'l') {
    slot = pick(1);
    if (!slot) {
      return;
    }
    if (!vm_savegame_exists(slot)) {
      message("No game there. Press a key.");
      return;
    }
    show("Loading...");
    vm_load_game(slot);
  }
  else if (k == 'r') {
    show("Restart from the beginning? (y/n)");
    if (get_key() == 'y') {
      vm_flags |= VM_FLAGS_RESET_RESTART;
    }
  }
}

uint8_t v4_save_menu(void)
{
  if (!VAR_DIRECT(50)) {             /* VAR_MAINMENU_KEY 0: F1 is the */
    return 0;                        /* scripts' (the Passport's help) */
  }
  input_key_pressed = 0;
  menu();
  gfx_clear_dialog();
  return 1;
}
