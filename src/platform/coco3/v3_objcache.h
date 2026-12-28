/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Indy 3: the decoded strips of objects, kept between redraws. Scripts swap
 * the background figures' poses all the time, and decoding a strip from the
 * LFL costs far more than copying it. */
#ifndef SPUTM_V3_OBJCACHE_H
#define SPUTM_V3_OBJCACHE_H
#include <stdint.h>

#define OBJCACHE_MAX_HEIGHT 51    /* (a slot holds 4h image + h mask bytes) */

/* `keys` is any free buffer of 192 bytes. get returns 1 on a hit, with
 * image (and mask, if not 0) filled in. */
uint8_t v3_objcache_get(uint8_t block, uint16_t offset, uint16_t image_at,
                        uint8_t strip, uint8_t height, uint8_t *image,
                        uint8_t *mask, uint8_t *keys);
void v3_objcache_put(uint8_t block, uint16_t offset, uint16_t image_at,
                     uint8_t strip, uint8_t height, const uint8_t *image,
                     const uint8_t *mask);
void v3_objcache_flush(void);
#endif
