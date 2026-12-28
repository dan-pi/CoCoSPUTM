/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Verbs shown as pictures (Loom's distaff): verbOps sub-op 1 gives a verb
 * an object's image. They are kept apart from the text verbs' slots, one
 * entry per verb id, with a copy of the image (ScummVM's setVerbObject): the
 * room it came from is long gone when the verb is drawn.
 *
 * One entry point per code bank, to spare bank thunks. */
#ifndef SPUTM_V3_PICVERBS_H
#define SPUTM_V3_PICVERBS_H
#include <stdint.h>

#define PV_RESET  0   /* forget them all */
#define PV_IMAGE  1   /* id, a = object, b = column | row << 8, or PV_KEEP for a
                       * verb that has a picture; 1 if taken */
#define PV_KEEP   0xFFFFu
#define PV_STATE  2   /* id, a = 0 off, 1 on, 2 dim */
#define PV_POS    3   /* id, a = column, b = row */
#define PV_DELETE 4   /* id */
#define PV_SAVERESTORE 5 /* id = 1 save, 2 restore, 3 delete; a = first | last << 8; b = save id */
#define PV_DRAW   6   /* a = verbs shown */
#define PV_AT     7   /* a = column, b = row; the verb id there, or 0 */
#define PV_SAVE   8   /* write them to the saved game being written */
#define PV_LOAD   9   /* read them from the saved game being read */

#define PV_FORGET 10  /* the rows they are on were wiped */

uint8_t v3_picverb(uint8_t cmd, uint8_t id, uint16_t a, uint16_t b);
/* PV_DRAW and PV_AT (v3_picdraw.c). */
uint8_t v3_picdraw(uint8_t cmd, uint8_t id, uint16_t a, uint16_t b);
/* (gfx_coco.c) The horizontal offset of screen B (b) or A; show: pictures
 * are on the text rows, which then follow the offset; hides the cursor. */
uint8_t gfx_picture_screen(uint8_t b, uint8_t show);
#endif
