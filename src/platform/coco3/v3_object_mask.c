#include "v3_object_mask.h"
#include "map.h"
#include "v3_fullheight_map.h"
#include "v3_lfl_room.h"
#ifndef V3_OBJECT_MASK_GET
#define V3_OBJECT_MASK_GET(at) (((const uint8_t *)0x8000)[at])
#endif
#ifndef V3_OBJECT_MASK_PUT
#define V3_OBJECT_MASK_PUT(at,value) (((uint8_t *)0x8000)[at]=(value))
#endif
#define V3_VIEW_MASK_BLOCK V3_FH_VIEW_MASK
uint8_t v3_object_mask_apply(int16_t strip, int16_t y, uint8_t height,
                             const uint8_t *mask, uint8_t combine_or)
{
  uint8_t saved;
  uint16_t row;
  int32_t screen_y;
  if (!height) return 1;
  if (strip<0 || strip>=40) return 1;
  saved=MAP_MMU(SLOT_DATA0);
  MAP_MMU(SLOT_DATA0)=V3_VIEW_MASK_BLOCK;
  for(row=0;row<height;++row) {
    screen_y=(int32_t)y+row;
    if (screen_y>=0 && screen_y<200) {
      uint16_t at=(uint16_t)strip*200+(uint16_t)screen_y;
      uint8_t value=mask[row];
      if(combine_or) value |= V3_OBJECT_MASK_GET(at);
      V3_OBJECT_MASK_PUT(at,value);
    }
  }
  MAP_MMU(SLOT_DATA0)=saved;
  return 1;
}

uint8_t v3_object_mask_from_lfl(uint8_t block, uint16_t offset, uint16_t len,
                                uint16_t image_at, uint16_t width, uint8_t height,
                                uint16_t strip, int16_t view_strip, int16_t y,
                                uint8_t combine_or, uint8_t *scratch,
                                uint16_t capacity, uint8_t *mask)
{
  if (view_strip<0 || view_strip>=40) return 1;
  if (!v3_lfl_object_mask(block,offset,len,image_at,width,height,strip,
                          scratch,capacity,mask)) return 0;
  return v3_object_mask_apply(view_strip,y,height,mask,combine_or);
}
