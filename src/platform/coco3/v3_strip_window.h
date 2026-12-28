/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SPUTM_V3_STRIP_WINDOW_H
#define SPUTM_V3_STRIP_WINDOW_H
#include <stdint.h>
/* Prototype v3 layout only. Requires the v3 memory map to reserve bitmap
 * $13-$17 and mask $2A-$2B; incompatible with the current running engine.
 * Input buffers must be in fixed mapped RAM outside slot 4 and not overlap
 * these physical blocks. The mapping is restored before returning. */
uint8_t v3_strip_window_store(uint8_t slot, uint8_t height,
                              const uint8_t *image, const uint8_t *mask);
#endif
