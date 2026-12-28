/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* The resource heap's id-per-page table (resource.c's alone) as its own unit,
 * so that the v3 builds can keep it in resource.c's code bank: their fixed
 * data is full.
 */
#include <stdint.h>

uint8_t page_res_index[256];
