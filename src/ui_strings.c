/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 * Derived from MEGASPUTM and ScummVM; see COPYRIGHT for full attributions.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* MEGASPUTM - Graphic Adventure Engine for the MEGA65
 *
 * MEGASPUTM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "ui_strings.h"
#include "vm.h"
#include <stdlib.h>
#include <string.h>

char *ui_strings[UI_STR_COUNT];

static char *add_string(const char *str);

void init_strings_en(void)
{
  ui_strings[UI_STR_PREP_IN]     = add_string("in");
  ui_strings[UI_STR_PREP_WITH]   = add_string("with");
  ui_strings[UI_STR_PREP_ON]     = add_string("on");
  ui_strings[UI_STR_PREP_TO]     = add_string("to");
  ui_strings[UI_STR_PAUSED]      = add_string("Game paused, press SPACE to continue.");
  ui_strings[UI_STR_SWITCH_DISK] = add_string("Please Insert Disk %d.  Press RETURN");
  ui_strings[UI_STR_RESTART]     = add_string("Are you sure you want to restart? (y/n)");

  restart_key_yes = 'y';
}

#ifndef GAME_PASS                       /* (the sampler is in English only) */
void init_strings_de(void)
{
  // Upstream font: '[' ($5B) is ue, backslash ($5C) is ae.
  // Use literal glyph codes: CMOC joins adjacent strings before reading hex escapes.
  ui_strings[UI_STR_PREP_IN]     = add_string("mit");
  ui_strings[UI_STR_PREP_WITH]   = add_string("mit");
  ui_strings[UI_STR_PREP_ON]     = add_string("mit");
  ui_strings[UI_STR_PREP_TO]     = add_string("zu");
  ui_strings[UI_STR_PAUSED]      = add_string("PAUSE - Zum Spielen Leertaste dr[cken.");
  ui_strings[UI_STR_SWITCH_DISK] = add_string("Diskette %d einlegen.  Best\\tige EINGABE.");
  ui_strings[UI_STR_RESTART]     = add_string("Wollen Sie neu starten? (j/n)");

  restart_key_yes = 'j';
}
#endif

#ifndef GAME_MM
void init_strings_es(void)
{
  ui_strings[UI_STR_PREP_IN]     = add_string("en");
  ui_strings[UI_STR_PREP_WITH]   = add_string("con");
  ui_strings[UI_STR_PREP_ON]     = add_string("en");
  ui_strings[UI_STR_PREP_TO]     = add_string("a");
  ui_strings[UI_STR_PAUSED]      = add_string("Juego pausado. ESPACIO para continuar");
  ui_strings[UI_STR_SWITCH_DISK] = add_string("Inserta el disco %d y pulsa RETURN.");
  ui_strings[UI_STR_RESTART]     = add_string("?Quieres reiniciar? (s/n)");

  restart_key_yes = 's';
}
#endif

static char *add_string(const char *str)
{
  char *ptr = (char *)malloc(strlen(str) + 1);
#ifndef GAME_MM
  if (!ptr) {
    fatal_error(ERR_OUT_OF_HEAP_MEMORY);
  }
#endif
  strcpy(ptr, str);
  return ptr;
}

