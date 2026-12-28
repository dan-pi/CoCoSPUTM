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

#include <stdint.h>
#include "vm.h"

/* Scripts starting scripts. (v3 builds define GAME_MM too.) The stack runs
 * down from $0600 and each level costs about 60 bytes (measured in Indy3);
 * the deepest call chain under a script costs about 500 more, so 12 levels
 * stay clear of the vectors at $0100. ScummVM allows 15. */
#if defined(SCUMM_V3)
#define SCRIPT_MAX_NESTING 12
#elif defined(GAME_MM)
#define SCRIPT_MAX_NESTING 6
#else
#define SCRIPT_MAX_NESTING 15
#endif
extern uint8_t __attribute__((zpage)) parallel_script_count;

// code_init functions
void script_init(void);

// code_main functions
void script_schedule_init_script(void);
void script_run_cycle(void);
void script_prepare_save(void);
void script_restore_context(void);
uint8_t script_execute_slot(uint8_t slot);
uint16_t script_get_current_pc(void);
void script_break(void);
#ifdef SCUMM_V3
#define V3_FIRST_LOCAL_SCRIPT 200
/* offset of a room's local script from the start of the room resource */
uint16_t script_local_offset(uint8_t script_id);
#endif
/* where a global script's code starts: past its block header */
#ifdef SCUMM_V4
#define V4_BLOCK 6                 /* a v4 block's header: size, two letters */
#define V3_GLOBAL_CODE V4_BLOCK
uint16_t v4_room_block(char t0, char t1, int16_t id);
#else
#define V3_GLOBAL_CODE 4
#endif
uint8_t script_start(uint8_t script_id);
void script_execute_room_script(uint16_t room_script_offset);
void script_execute_object_script(uint8_t verb, uint16_t object, uint8_t background);
void script_stop_slot(uint8_t slot);
void script_stop(uint8_t script_id);
void script_print_slot_table(void);
uint8_t script_is_room_object_script(uint8_t slot);

