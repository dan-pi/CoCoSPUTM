/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Private to the v3 navigation bank. Use accessors across banks. */
#include <stdint.h>
#include "walk_box.h"
#include "walk_near_v3.h"
uint8_t walk_box_classes[256];

/* The last answers of walkbox_correct_pixels: scripts ask how far an actor is
 * from a thing at every turn, mostly with neither having moved. */
walk_near_t walk_near[WALK_NEAR];
uint8_t walk_near_next;
