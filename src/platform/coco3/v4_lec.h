/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Monkey Island's files on the disks (v4_lec.c). */
#pragma once

#include <stdint.h>

/* kinds, as v4_lec_core.h has them */
#define V4_LEC_SCRIPT 0
#define V4_LEC_COSTUME 2
#define V4_LEC_ROOM 3

uint8_t v4_lec_index(void);                        /* 0: not Monkey Island's files */
uint16_t v4_lec_find(uint8_t kind, uint8_t id);    /* its length, 0: none */
uint16_t v4_lec_load(uint16_t page);  /* what was found, to a page as map.h counts */
/* Sound `id`'s track into the blocks from `block`; its length, 0: none, or it
 * doesn't fit. `max`:
 *   1 on          its PCjr track, in that many blocks
 *   0             ... in one, past a long tune (SOUND_TAIL)
 *   V4_ADLIB      its AdLib track, if an effect: loaded where the effect
 *                 player takes it (`block` isn't used); if music, only its
 *                 length, with V4_ADLIB_MUSIC
 *   V4_ADLIB + 1  its AdLib track, whichever */
#define V4_ADLIB       0x80
#define V4_ADLIB_MUSIC 0x8000u
uint16_t v4_lec_sound(uint8_t id, uint8_t block, uint8_t max);
