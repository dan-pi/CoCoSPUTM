/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "memmap.h"
#include "v3_fullheight_renderer.h"
#include "v3_strip_composite.h"

uint8_t v3_renderer_restore(v3_fullheight_renderer *r, uint8_t first_column,
                            uint8_t columns, uint8_t source_y, uint8_t screen_y,
                            uint8_t rows, uint8_t screen_block, uint8_t xoff)
{
  uint8_t slot, column, end;
  if (!r->ready || (uint16_t)first_column+columns>40 ||
      (uint16_t)source_y+rows>200 || (uint16_t)screen_y+rows>200 ||
      (uint16_t)xoff+((uint16_t)first_column+columns)*4>256 ||
      (screen_block!=0 && screen_block!=7)) return 0;
  slot=(uint8_t)((r->composed_left+first_column)%48u);
  end=first_column+columns;
  for (column=first_column;column<end;++column) {
    if (!v3_composite_restore(slot,column,source_y,screen_y,rows,screen_block,xoff))
      return 0;
    if (++slot==48) slot=0;
  }
  return 1;
}
