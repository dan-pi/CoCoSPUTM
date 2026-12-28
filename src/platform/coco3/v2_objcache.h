/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Zak and MM: unpacked object images (v2_objcache.c). */
#ifndef SPUTM_V2_OBJCACHE_H
#define SPUTM_V2_OBJCACHE_H
#include <stdint.h>

/* Draw an object's picture into the composite at view strip screen_x, y, w, h
 * in 8-pixel cells; src is its heap address. Returns the offset after the
 * picture (as room_decode does). Images that are small and wholly on show are
 * kept unpacked and copied the next time. */
uint16_t v2_comp_object(uint16_t src, int8_t screen_x, uint8_t y, uint8_t w, uint8_t h);
void v2_objcache_flush(void);
#endif
