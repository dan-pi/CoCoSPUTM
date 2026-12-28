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

enum res_type_t {
    RES_TYPE_NONE = 0,
    RES_TYPE_ROOM,
    RES_TYPE_COSTUME,
    RES_TYPE_SCRIPT,
    RES_TYPE_SOUND,
    RES_TYPE_HEAP
};

enum res_type_flags_t {
  RES_TYPE_MASK   = 0x07,
  RES_LOCKED_MASK = 0x80,
  RES_ACTIVE_MASK = 0x40
};

// code_init functions
void res_init(void);

// code_main functions
uint8_t res_provide(uint8_t type_and_flags, uint8_t id, uint8_t hint);
#ifdef GAME_MM
void res_provide_music(uint8_t id);
#else
void res_precache(uint8_t type, uint8_t id);
void res_load_sound(uint8_t id, uint8_t __huge *dest);
#endif
void res_deactivate_and_unlock_all(void);
uint8_t __huge *res_get_huge_ptr(uint8_t slot);

/* Where a loaded resource is, for map_ds_resource. The v3 and v4 games' costumes
 * may be past the heap's 256 pages, in their own area (costume_heap.c), so
 * theirs is 16 bits: only these calls give or take such a page. res_provide
 * of a costume loads it, and its result means nothing. */
#if defined(GAME_MONKEY) || defined(GAME_LOOM) || defined(GAME_INDY3)
#define COSTUME_AREA
#endif
/* the area is only the costumes', none of it lent to sounds */
#if defined(GAME_PASS) || defined(GAME_INDY3)
#define COSTUME_AREA_OWN
#endif
#ifdef COSTUME_AREA
typedef uint16_t res_page_t;
res_page_t res_provide_page(uint8_t type, uint8_t id, uint8_t hint);
void res_activate_costume(res_page_t page);
void res_deactivate_costume(res_page_t page);
#else
typedef uint8_t res_page_t;
#define res_provide_page        res_provide
#define res_activate_costume    res_activate_slot
#define res_deactivate_costume  res_deactivate_slot
#endif
void res_reset(void);
void res_lock(uint8_t type, uint8_t id, uint8_t hint);
void res_unlock(uint8_t type, uint8_t id, uint8_t hint);
void res_activate(uint8_t type, uint8_t id, uint8_t hint);
void res_deactivate(uint8_t type, uint8_t id, uint8_t hint);
void res_activate_slot(uint8_t slot);
void res_deactivate_slot(uint8_t slot);
uint8_t res_get_locked_resources(uint16_t *locked_resources, uint8_t max_entries);
uint8_t res_get_flags(uint8_t slot);
uint8_t res_get_num_locked(void);
uint16_t res_get_type_and_index(uint8_t slot);
uint8_t res_reserve_heap(uint8_t size_blocks);
void res_free_heap(uint8_t slot);

