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

#pragma once

#ifdef GAME_MM
#include "vm.h"
#include <stdint.h>

#define INDEX_FILE_CHKS 0xdd69
#else
#include <stdint.h>
#endif

#ifdef SCUMM_V3
#define NUM_GAME_OBJECTS 1000      /* V3_NUM_OBJECTS */
#else
#define NUM_GAME_OBJECTS 780
#endif
#define NUM_ROOMS 61
#define NUM_COSTUMES 40
#ifdef GAME_MM
#define NUM_SCRIPTS 179
#define NUM_SOUNDS 120

#define MAX_DISKS 2
#else
#define NUM_SCRIPTS 155
#define NUM_SOUNDS 120
#define ROOM_SID_SOUNDS 60

#define MAX_DISKS 2
#define DISK_ID_POS 3

enum {
  LANG_EN,
  LANG_DE,
  LANG_ES,
  LANG_COUNT
};
#endif

extern char disk_header[29];
extern uint16_t index_lang_chks[LANG_COUNT];
#ifndef GAME_MM
extern char disk_image[];
extern char disk_saves[];
#endif

