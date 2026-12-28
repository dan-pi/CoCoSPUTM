/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "v3_fullheight_renderer.h"
#include "v3_strip_composite.h"
#include "v3_object_mask.h"
#ifdef OBJ_CACHE
#include "v3_objcache.h"
#endif

uint8_t v3_renderer_object(v3_fullheight_renderer *r, uint16_t image_at,
                           uint16_t room_strip, int16_t y, uint16_t width,
                           uint8_t height, uint8_t transparent,
                           uint8_t has_mask, uint8_t combine_or)
{
  v3_window_cache *c=&r->cache;
  uint16_t strip, count;
  if (!r->ready || !width || (width & 7) || !height || height>200) return 0;
  count=width >> 3;
  for (strip=0;strip<count;++strip) {
    uint16_t absolute=room_strip+strip;
    uint16_t column;
    uint8_t slot;
    if (absolute<room_strip) return 0;
    if (absolute<c->view_left) continue;
    column=absolute-c->view_left;
    if (column>=40) break;
#ifdef V3_PARTIAL
    if (r->part && !r->only[column]) continue;
#endif
    slot=(uint8_t)(absolute%48u);
#ifdef OBJ_CACHE
    if (height<=OBJCACHE_MAX_HEIGHT &&
        v3_objcache_get(c->block,c->offset,image_at,(uint8_t)strip,height,
                        c->image,has_mask?c->mask:(uint8_t *)0,c->scratch)) {
    } else {
#endif
    if (!v3_lfl_object_strip(c->block,c->offset,c->len,image_at,width,height,
                             strip,c->scratch,c->capacity,c->image)) return 0;
    if (has_mask &&
        !v3_lfl_object_mask(c->block,c->offset,c->len,image_at,width,height,
                            strip,c->scratch,c->capacity,c->mask)) return 0;
#ifdef OBJ_CACHE
    if (height<=OBJCACHE_MAX_HEIGHT)
      v3_objcache_put(c->block,c->offset,image_at,(uint8_t)strip,height,
                      c->image,has_mask?c->mask:(uint8_t *)0);
    }
#endif
    if (!v3_composite_object_strip(slot,y,height,c->image,transparent) ||
        (has_mask &&
         !v3_object_mask_apply((int16_t)column,y,height,c->mask,combine_or)))
      return 0;
#ifdef V4_PLANE2
    if (v4_two_planes &&
        !v4_object_plane2((const uint8_t *)c,image_at,width,height,strip,slot,y)) return 0;
#endif
  }
  return 1;
}
