/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SPUTM_V3_FULLHEIGHT_RENDERER_H
#define SPUTM_V3_FULLHEIGHT_RENDERER_H
#include "v3_window_cache.h"

/* Background-only integration for an already loaded, decoded v3 room.
 * The caller owns and pins the resource and the three working buffers. Image
 * needs 800 bytes, mask 200 bytes; all buffers must be outside MMU slots 4-5.
 * The full-height physical blocks must be reserved before calling this API. */
typedef struct {
  v3_window_cache cache;
  uint16_t composed_left;
  uint8_t ready, build_column;
#ifdef V3_PARTIAL
  uint8_t part, only[40];   /* part 1: objects draw only the strips in only[];
                               2: step decodes the view's strips, no more */
#endif
} v3_fullheight_renderer;

uint8_t v3_renderer_init(v3_fullheight_renderer *r, uint8_t block,
                         uint16_t offset, uint16_t len, uint16_t strips,
                         uint8_t *scratch, uint16_t capacity,
                         uint8_t *image, uint8_t *mask);
/* Adapters for the reserved $37 workspace. The renderer state must be in
 * always-mapped RAM, and the room stays pinned until reinitialisation. Call
 * workspace_step/object rather than their underlying functions when these
 * buffers are used. The full-height cache map must already be active. */
uint8_t v3_renderer_room(v3_fullheight_renderer *r, uint8_t block,
                         uint16_t offset, uint16_t len, uint16_t strips);
/* Initialise from an activated room's resource-heap page. The loaded room
 * must retain its original little-endian header and decoded strip data. */
uint8_t v3_renderer_room_slot(v3_fullheight_renderer *r, uint8_t slot);
uint8_t v3_renderer_workspace_step(v3_fullheight_renderer *r, uint16_t budget);
uint8_t v3_renderer_workspace_object(v3_fullheight_renderer *r, uint16_t image_at,
                                     uint16_t room_strip, int16_t y, uint16_t width,
                                     uint8_t height, uint8_t transparent,
                                     uint8_t has_mask, uint8_t combine_or);
void v3_renderer_view(v3_fullheight_renderer *r, uint16_t left);
/* Rebuild the base composite and mask after scene objects have changed. */
void v3_renderer_invalidate(v3_fullheight_renderer *r);
/* 0 error, 1 loading, 2 background and view mask ready. Each call decodes
 * at most budget pixels or copies one strip and its mask. */
uint8_t v3_renderer_step(v3_fullheight_renderer *r, uint16_t budget);
/* Draw the ready background into one 256-byte-stride screen. */
/* Restore a dirty rectangle from the composite. All row coordinates are
 * pixels, while first_column and columns count eight-pixel strips. */
uint8_t v3_renderer_restore(v3_fullheight_renderer *r, uint8_t first_column,
                            uint8_t columns, uint8_t source_y, uint8_t screen_y,
                            uint8_t rows, uint8_t screen_block, uint8_t xoff);
/* Draw a room object's visible strips in scene order. image_at is relative
 * to the pinned room. Set has_mask only when the object has a mask plane;
 * transparent is 0..15 or 255 for an opaque object. */
uint8_t v3_renderer_object(v3_fullheight_renderer *r, uint16_t image_at,
                           uint16_t room_strip, int16_t y, uint16_t width,
                           uint8_t height, uint8_t transparent,
                           uint8_t has_mask, uint8_t combine_or);
/* Apply the current view mask to an actor canvas, then draw it. sx and sy
 * are viewport-relative; screen_top+viewport_rows must not exceed 200. */
uint8_t v3_renderer_actor(v3_fullheight_renderer *r, uint16_t canvas,
                          uint8_t width, uint8_t height, int16_t sx, int16_t sy,
                          uint8_t masking, uint8_t screen_block,
                          uint8_t screen_top, uint8_t viewport_rows);
#endif
