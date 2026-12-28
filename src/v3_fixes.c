/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Mistakes in Loom's own scripts that the originals show
 * too, and that ScummVM puts right (script_v5.cpp, its WORKAROUNDs). They are
 * here, out of bank 1 with the opcodes, which is full. */

#include <stdint.h>
#include "vm.h"
#include "actor.h"
#include "script.h"

#ifdef GAME_LOOM
/* The script to start in place of this one (0: none), and in the high byte a
 * first argument, if it has none. */
uint16_t loom_script_to_start(uint8_t script_id)
{
  uint8_t room = VAR_DIRECT8(VAR_SELECTED_ROOM);
  /* The way the original skipped the code wheel (the "Classic Adventures"
   * release): room 69's script 201 runs 205 instead. */
  if (script_id == 201 && room == 69) return 205;
  /* Rusty's ghost would jump from one spot to another when Bobbin tries to
   * leave the plateau while it first appears (98; bug #13370). */
  if (script_id == 207 && vm_is_script_running(98)) return 0;
  /* The shepherds' "We are the masters of stealth" names nobody to say it:
   * the one the draft was used on (objects 422-425), or 4 for one who left. */
  if (script_id == 232 && room == 23 && active_script_slot != 0xff &&
      vm_state.proc_object_id_msb[active_script_slot] == (422 >> 8)) {
    uint8_t who = vm_state.proc_script_or_object_id[active_script_slot];
    if (who >= (422 & 0xff) && who <= (425 & 0xff)) {
      who -= 420 & 0xff;
      if (who == 3 && actors.local_id[3] == 0xff) who = 4;
      return (uint16_t)who << 8 | 232;
    }
  }
  return script_id;
}
#endif
