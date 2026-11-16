/* SPUTM-CoCo - room graphics (room_asm.asm)
 *
 * A room's picture lives in 8-pixel strips of 128 rows x 4 bytes from
 * physical block BLK_ROOM_BITMAP (16 strips a block); its mask, 128 bytes
 * per 8-pixel column, from BLK_ROOM_MASK. The screen is 40 columns of 8x8
 * characters by 25 rows: dialog rows 0-1, the room in pixel rows 16-143,
 * the sentence in row 18, verbs and inventory below.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef SPUTM_ROOM_H
#define SPUTM_ROOM_H

#include "stdint.h"

#define ROOM_ROWS        128
#define ROOM_SCREEN_ROW  16      /* first pixel row of the play area */
#define ROOM_MAX_STRIPS  120     /* 960 pixels */

/* Decode a SCUMM v2 RLE picture starting src_off bytes into src_block
 * (it may run on through the following blocks) to strips first_strip...,
 * rows row0... Returns the offset just past its data. */
uint16_t room_decode(uint8_t src_block, uint16_t src_off, int8_t first_strip,
                     uint8_t row0, uint16_t width, uint8_t height);

/* Cooperative background decoding. begin has the same arguments as
 * room_decode; step consumes up to pairs two-pixel columns and returns
 * nonzero while more remain. A zero budget means one unit. MMU mappings
 * and interrupt masks are restored at every API boundary. Only one job
 * may be active: do not call room/actor/text helpers between steps.
 * Cursor refresh and IRQ audio/input are safe between steps. */
void room_decode_begin(uint8_t src_block, uint16_t src_off, int8_t first_strip,
                       uint8_t row0, uint16_t width, uint8_t height);
uint8_t room_decode_step(uint8_t pairs);
void room_decode_mask_begin(uint8_t src_block, uint16_t src_off, uint8_t columns);
uint8_t room_decode_mask_step(uint8_t runs);

/* Decode a room's mask (columns of 8 pixels). */
void room_decode_mask(uint8_t src_block, uint16_t src_off, uint8_t columns);

/* Copy 40 strips from strip `camera` to the screen at pixel row screen_row;
 * show_mask draws the mask instead (set bits white). */
void room_blit(uint8_t camera, uint8_t screen_block, uint8_t screen_row,
               uint8_t show_mask);

/* Draw text on the 40x25 character grid; stops at NUL or column 40. */
void text_draw(uint8_t screen_block, uint8_t col, uint8_t row, const char *s,
               uint8_t fg, uint8_t bg);

/* Sum of the first `strips` strips' bytes (tests). */
uint16_t room_strip_sum(uint8_t strips);

/* Copy or clear whole strips; a strip bitmap is given by its first block. */
void room_copy_strips(uint8_t src_block, uint8_t src_strip, uint8_t dst_block,
                      uint8_t dst_strip, uint8_t count);
void room_clear_strips(uint8_t block, uint8_t strip, uint8_t count);

/* The strip bitmap room_decode, room_blit and room_strip_sum work on (its
 * first block; BLK_ROOM_BITMAP to start with) and how many strips it has.
 * room_decode stores nothing outside strips 0..room_strips-1, so
 * first_strip may be negative (an object off the left edge). */
#ifdef SCUMM_V3
extern uint8_t room_blit_rows;   /* rows room_blit draws (ROOM_ROWS; 16 for a band) */
extern uint8_t text_transp;      /* text_draw leaves the pixels around the letters alone */
#endif
extern uint8_t room_block;
extern uint8_t room_strips;

#endif


