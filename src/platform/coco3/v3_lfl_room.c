/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "v3_lfl_room.h"
#include "v3_lfl_banked.h"
#include "v3_native_strip.h"
#ifdef V4_PLANE2
#include <string.h>
#include "memmap.h"
#include "map.h"
#include "v3_fullheight_map.h"
#include "v3_window_cache.h"
#endif

/* Copy from a resource-relative offset without assuming a fixed MMU mapping. */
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

/* The loader normalises room header words; image/mask tables stay little-endian. */
static uint8_t lfl_room_word(uint8_t block,uint16_t offset,uint16_t len,
                             uint16_t at,uint16_t *word)
{
  uint8_t b[2];
  if(!lfl_read(block,offset,len,at,b,2)) return 0;
  *word=((uint16_t)b[0]<<8)|b[1];
  return 1;
}

uint8_t v3_lfl_strip_begin(v3_lfl_strip_job *j, uint8_t block, uint16_t offset,
                            uint16_t len, uint16_t strip, uint8_t *scratch,
                            uint16_t capacity, uint8_t *image, uint8_t *mask)
{
  uint16_t w,h,base,size,rel,plane,n,next;
  j->state=0;
  if (offset >= 0x2000 || !capacity || len < 12) return 0;
  if (!lfl_room_word(block,offset,len,4,&w) || !lfl_room_word(block,offset,len,6,&h) ||
      !lfl_room_word(block,offset,len,10,&base)) return 0;
  if (!w || (w & 7) || !h || h > 200 || strip >= (w >> 3)) return 0;
  if (!lfl_word(block,offset,len,base,&size) || size < 2 || size > len - base) return 0;
  if (strip >= (size - 2)/2 || !lfl_word(block,offset,len,base+2+strip*2,&rel)) return 0;
  if (rel >= size || rel < 2+(w >> 2)) return 0;
  j->block=block; j->offset=offset; j->len=len; j->height=(uint8_t)h;
  j->scratch=scratch; j->capacity=capacity; j->image=image; j->mask=mask;
  j->image_at=base+rel; j->image_limit=size-rel; n=j->image_limit;
  if (strip+1 < (w >> 3) && lfl_word(block,offset,len,base+4+strip*2,&next) &&
      next>rel && next<=size) n=next-rel;
  if (n>capacity) n=capacity;
  if (!lfl_read(block,offset,len,j->image_at,scratch,n)) return 0;
  j->loaded=n; j->mask_at=0; plane=base+size;
#ifdef SCUMM_V4
#ifdef V4_PLANE2
  v4_two_planes=0; j->mask2_at=0;
#endif
  /* v4's mask starts with its size, then the table: offsets from the size
   * word.  One too small for a table is a room with nothing masked. */
  if (plane <= len-2 && lfl_word(block,offset,len,plane,&next) &&
      next > (w >> 2) && next <= len-plane) {
    if (!lfl_word(block,offset,len,plane+2+strip*2,&rel)) return 0;
    if (rel && rel < next) j->mask_at=plane+rel;
#ifdef V4_PLANE2
    plane+=next;
    if (h==V4_PLANE2_ROW && plane <= len-2 && lfl_word(block,offset,len,plane,&next) &&
        next > (w >> 2) && next <= len-plane) {
      v4_two_planes=1;
      if (!lfl_word(block,offset,len,plane+2+strip*2,&rel)) return 0;
      if (rel && rel < next) j->mask2_at=plane+rel;
    }
#endif
  }
#else
  if (plane <= len-2 && strip < (len-plane)/2) {
    if (!lfl_word(block,offset,len,plane+strip*2,&rel)) return 0;
    if (rel && rel < len-plane) j->mask_at=plane+rel;
  }
#endif
  if (!v3_native_image_begin(&j->image_job,scratch,n,(uint8_t)h,image)) return 0;
  j->state=1;
  return 1;
}

#ifdef V4_PLANE2
uint8_t v4_two_planes;

static uint8_t strip_mask(v3_lfl_strip_job *j, uint16_t at, uint8_t *out)
{
  uint16_t n;
  memset(out,0,j->height);
  if (!at) return 1;
  n=j->len-at;
  if (n>(uint16_t)j->height*2) n=(uint16_t)j->height*2;
  if (n>j->capacity) n=j->capacity;
  return lfl_read(j->block,j->offset,j->len,at,j->scratch,n) &&
         v3_native_mask(j->scratch,n,j->height,out);
}
#endif

uint8_t v3_lfl_strip_step(v3_lfl_strip_job *j, uint16_t budget)
{
#ifndef V4_PLANE2
  uint8_t y;
#endif
  uint8_t status;
  uint16_t n;
  if (j->state == 2) return 2;
  if (j->state != 1) return 0;
  status=v3_native_image_step(&j->image_job,budget);
  if (status == 1) return 1;
  if (!status) {
    n=j->image_limit > j->capacity ? j->capacity : j->image_limit;
    if (n<=j->loaded || !lfl_read(j->block,j->offset,j->len,j->image_at,j->scratch,n) ||
        !v3_native_image_begin(&j->image_job,j->scratch,n,j->height,j->image)) {
      j->state=0; return 0;
    }
    j->loaded=n;
    return 1;
  }
#ifdef V4_PLANE2
  if (!strip_mask(j,j->mask_at,j->mask) ||
      (v4_two_planes && !strip_mask(j,j->mask2_at,j->image+V4_PLANE2_ROW*4))) {
    j->state=0; return 0;
  }
#else
  for (y=0;y<j->height;++y) j->mask[y]=0;
  if (j->mask_at) {
    n=j->len-j->mask_at;
    if (n>(uint16_t)j->height*2) n=(uint16_t)j->height*2;
    if (n>j->capacity) n=j->capacity;
    if (!lfl_read(j->block,j->offset,j->len,j->mask_at,j->scratch,n) ||
        !v3_native_mask(j->scratch,n,j->height,j->mask)) { j->state=0; return 0; }
  }
#endif
  j->state=2;
  return 2;
}

uint8_t v3_lfl_object_mask(uint8_t block, uint16_t offset, uint16_t len,
                           uint16_t image_at, uint16_t width, uint8_t height,
                           uint16_t strip, uint8_t *scratch, uint16_t capacity,
                           uint8_t *mask)
{
  uint16_t image_size,plane,rel,n;
  uint8_t i;
  if (offset>=0x2000 || !width || (width & 7) || !height || height>200 ||
      strip >= (width >> 3) || !capacity) return 0;
  if (!lfl_word(block,offset,len,image_at,&image_size) || image_size<2 ||
      image_size>len-image_at) return 0;
  plane=image_at+image_size;
#ifdef SCUMM_V4
  /* (with no mask there is only its size word: a wide object, last before
   * little code, has less than a table's length after it) */
  if (!lfl_word(block,offset,len,plane,&n)) return 0;
  rel=0;                             /* (too small for a table: no mask) */
  if (n > (width >> 2) && !lfl_word(block,offset,len,plane+2+strip*2,&rel)) return 0;
#else
  if (plane > len || (width >> 2) > len-plane) return 0;
  if (!lfl_word(block,offset,len,plane+strip*2,&rel)) return 0;
#endif
  if (!rel) { for(i=0;i<height;++i) mask[i]=0; return 1; }
  if (rel < (width >> 2) || rel >= len-plane) return 0;
  n=len-plane-rel;
  if(n>(uint16_t)height*2) n=(uint16_t)height*2;
  if(n>capacity) n=capacity;
  if(!lfl_read(block,offset,len,plane+rel,scratch,n)) return 0;
  return v3_native_mask(scratch,n,height,mask) != 0;
}

#ifdef V4_PLANE2
uint8_t v4_object_plane2(const uint8_t *cache, uint16_t image_at, uint16_t width,
                         uint8_t height, uint16_t strip, uint8_t slot, int16_t y)
{
  const v3_window_cache *c=(const v3_window_cache *)cache;
  uint8_t saved;
  uint16_t size;
  /* (past the picture is plane 1, and past that plane 2) */
  if (!lfl_word(c->block,c->offset,c->len,image_at,&size) ||
      !v3_lfl_object_mask(c->block,c->offset,c->len,image_at+size,width,height,
                          strip,c->scratch,c->capacity,c->mask)) return 0;
  if (y<0 || y+(int16_t)height>V4_PLANE2_ROW) return 1;
  saved=MAP_MMU(SLOT_DATA0) & 0x3F;
  MAP_MMU(SLOT_DATA0)=V4_PLANE2_BLOCK(slot);
  memcpy(V4_PLANE2_AT(slot)+(uint16_t)y,c->mask,height);
  MAP_MMU(SLOT_DATA0)=saved;
  return 1;
}
#endif
