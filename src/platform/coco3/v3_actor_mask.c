#include "v3_actor_mask.h"
#include "map.h"
#include "v3_fullheight_map.h"
#ifndef V3_MASK_READ
#define V3_MASK_READ(at) (((const uint8_t *)0x8000)[at])
#endif
#ifndef V3_CANVAS_CLEAR
#define V3_CANVAS_CLEAR(at) (((uint8_t *)0xa000)[at]=0)
#endif
#define V3_VISIBLE_MASK V3_FH_VIEW_MASK
#define V3_CANVAS_BLOCK V3_FH_ACTOR_FIRST

uint8_t v3_actor_mask(uint16_t canvas_offset, uint8_t width, uint8_t height,
                      int16_t sx, int16_t sy)
{
  uint8_t saved4,saved5,saved6;
  uint16_t col,row,canvas;
  int32_t x,y;
  if ((uint32_t)canvas_offset+(uint16_t)width*height > 0x4000UL) return 0;
  if (!width || !height) return 1;
  saved4=MAP_MMU(SLOT_DATA0); saved5=MAP_MMU(SLOT_DATA1); saved6=MAP_MMU(SLOT_DATA2);
  MAP_MMU(SLOT_DATA0)=V3_VISIBLE_MASK;
  MAP_MMU(SLOT_DATA1)=V3_CANVAS_BLOCK;
  MAP_MMU(SLOT_DATA2)=V3_CANVAS_BLOCK+1;
  canvas=canvas_offset;
  for(col=0;col<width;++col) {
    x=(int32_t)sx+col;
    if (x>=0 && x<320) {
      uint16_t mask_col=(uint16_t)(x >> 3)*200;
      uint8_t bit=(uint8_t)(0x80 >> (x & 7));
      for(row=0;row<height;++row) {
        y=(int32_t)sy+row;
        if (y>=0 && y<200 && (V3_MASK_READ(mask_col+(uint16_t)y) & bit))
          V3_CANVAS_CLEAR(canvas+row);
      }
    }
    canvas+=height;
  }
  MAP_MMU(SLOT_DATA0)=saved4; MAP_MMU(SLOT_DATA1)=saved5; MAP_MMU(SLOT_DATA2)=saved6;
  return 1;
}
