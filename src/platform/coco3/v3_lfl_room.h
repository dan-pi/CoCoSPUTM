/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SPUTM_V3_LFL_ROOM_H
#define SPUTM_V3_LFL_ROOM_H
#include <stdint.h>
#include "v3_native_strip.h"
typedef struct {
  v3_image_job image_job;
  uint8_t block, height, state;
  uint16_t offset, len, image_at, image_limit, loaded, mask_at, capacity;
  uint8_t *scratch, *image, *mask;
#ifdef V4_PLANE2
  uint16_t mask2_at;
#endif
} v3_lfl_strip_job;
#ifdef V4_PLANE2
/* Six of Monkey Island's rooms have a second depth plane (what is in front of
 * an actor whose walk box has mask 2), all 144 rows high: a strip's plane 2
 * is kept in the picture's unused rows from 144, 1 byte a row, and so goes
 * wherever the picture's strip is copied. */
#define V4_PLANE2_ROW 144
#define V4_PLANE2_BLOCK(slot) (V3_FH_COMPOSITE_FIRST + 3 + ((slot) >= 28))
#define V4_PLANE2_AT(slot) ((uint8_t *)(0x8000u + (V4_PLANE2_ROW - 128) * 4 + \
                            (uint16_t)((slot) >= 28 ? (slot) - 28 : (slot)) * 288))
extern uint8_t v4_two_planes;          /* this room is one of them */
/* An object's plane 2 strip, in the place of the room's in composite strip slot. */
uint8_t v4_object_plane2(const uint8_t *cache, uint16_t image_at, uint16_t width,
                         uint8_t height, uint16_t strip, uint8_t slot, int16_t y);
#endif
/* begin prepares the stream; step: 0 error, 1 pending, 2 complete.
 * Buffers and original resource remain valid until complete. The image
 * budget is in pixels; mask completion processes at most 200 rows. */
uint8_t v3_lfl_strip_begin(v3_lfl_strip_job *job, uint8_t block, uint16_t offset,
                            uint16_t len, uint16_t strip, uint8_t *scratch,
                            uint16_t capacity, uint8_t *image, uint8_t *mask);
uint8_t v3_lfl_strip_step(v3_lfl_strip_job *job, uint16_t budget);
/* Original XOR-decoded room in consecutive blocks, beginning at block:offset.
 * scratch and output buffers must be outside MMU slot 4; image needs 4*height
 * bytes, mask needs height. Scratch exhaustion and malformed data return 0.
 * Mask offset detection follows the provisional v3data.room_masks convention.
 */
/* Decode one original v3 object image strip from the loaded room resource.
 * image_at is resource-relative; image needs 4*height bytes. */
uint8_t v3_lfl_object_strip(uint8_t block, uint16_t offset, uint16_t len,
                            uint16_t image_at, uint16_t width, uint8_t height,
                            uint16_t strip, uint8_t *scratch, uint16_t capacity,
                            uint8_t *image);
/* Decode plane 1 of an original v3 object image. The caller supplies the
 * image's offset and dimensions from its object header. A zero mask offset
 * yields an all-zero strip. Plane presence must be established by caller. */
uint8_t v3_lfl_object_mask(uint8_t block, uint16_t offset, uint16_t len,
                           uint16_t image_at, uint16_t width, uint8_t height,
                           uint16_t strip, uint8_t *scratch, uint16_t capacity,
                           uint8_t *mask);
#endif
