/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "v3_lfl_room.h"
#include "v3_lfl_banked.h"

static uint8_t lfl_read(uint8_t block, uint16_t offset, uint16_t length,
                        uint16_t at, uint8_t *dst, uint16_t count)
{
  uint16_t low, to;
  if (at > length || count > length - at) return 0;
  low = offset + at;                 /* (17 bits, without 32-bit maths) */
  to = (uint16_t)block + ((uint8_t)(low >> 8) >> 5) + (low < at ? 8 : 0);
  if (to >= 0x40) return 0;
  return v3_lfl_copy((uint8_t)to, low & 0x1fff, dst, count);
}

static uint8_t lfl_word(uint8_t block, uint16_t offset, uint16_t len,
                        uint16_t at, uint16_t *word)
{
  uint8_t b[2];
  if (!lfl_read(block, offset, len, at, b, 2)) return 0;
  *word = (uint16_t)b[0] | ((uint16_t)b[1] << 8);
  return 1;
}

uint8_t v3_lfl_object_strip(uint8_t block, uint16_t offset, uint16_t len,
                            uint16_t image_at, uint16_t width, uint8_t height,
                            uint16_t strip, uint8_t *scratch, uint16_t capacity,
                            uint8_t *image)
{
  uint16_t size, rel, next, n, table;
  if (offset>=0x2000 || !width || (width & 7) || !height || height>200 ||
      strip >= (width >> 3) || !capacity || image_at>len || len-image_at<2)
    return 0;
  if (!lfl_word(block,offset,len,image_at,&size) || size>len-image_at ||
      size<2 || (width >> 2)>size-2) return 0;
  table=image_at+2+strip*2;
  if (!lfl_word(block,offset,len,table,&rel) || rel<2+(width >> 2) || rel>=size)
    return 0;
  n=size-rel;
  if (strip+1<(width >> 3) && lfl_word(block,offset,len,table+2,&next) &&
      next>rel && next<=size) n=next-rel;
  if (n>capacity) n=capacity;
  if (!lfl_read(block,offset,len,image_at+rel,scratch,n)) return 0;
  return v3_native_image(scratch,n,height,image)!=0;
}

