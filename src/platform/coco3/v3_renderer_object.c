#include "v3_fullheight_renderer.h"
#include "v3_strip_composite.h"
#include "v3_object_mask.h"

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
    if (!v3_lfl_object_strip(c->block,c->offset,c->len,image_at,width,height,
                             strip,c->scratch,c->capacity,c->image) ||
        !v3_composite_object_strip(slot,y,height,c->image,transparent)) return 0;
    if (has_mask &&
        (!v3_lfl_object_mask(c->block,c->offset,c->len,image_at,width,height,
                             strip,c->scratch,c->capacity,c->mask) ||
         !v3_object_mask_apply((int16_t)column,y,height,c->mask,combine_or)))
      return 0;
  }
  return 1;
}
