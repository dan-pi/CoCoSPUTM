/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* CMOC keeps the C library in cmoc.h */
#ifndef SPUTM_STDLIB_H
#define SPUTM_STDLIB_H
#include <cmoc.h>

/* The engine supplies these in engine_bank.c, not CMOC's C library. */
void *malloc(size_t size);
void free(void *ptr);
#endif

