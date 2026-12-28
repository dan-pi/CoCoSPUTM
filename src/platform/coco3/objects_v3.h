/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* the SCUMM v3 games' object table (objects_v3.c) */
#pragma once
#include <stdint.h>

#define V3_NUM_OBJECTS 1000             /* Loom's and Indy 3's index */
#define V3_OBJ_OWNER_STATE 3            /* the byte: owner low 4 bits, state high 4 */

uint8_t v3_obj_byte(uint16_t obj, uint8_t k);
void v3_obj_set_byte(uint16_t obj, uint8_t k, uint8_t v);
struct object_code;
uint8_t v3_obj_state_is(struct object_code *hdr, uint8_t want);
uint8_t v3_obj_class(uint16_t obj, uint8_t cls);     /* cls as the scripts number it */
void v3_obj_put_class(uint16_t obj, uint8_t cls, uint8_t set);
void v3_obj_clear_classes(uint16_t obj);
