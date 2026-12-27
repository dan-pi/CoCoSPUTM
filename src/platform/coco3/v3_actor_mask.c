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
#ifdef GAME_LOOM
extern uint8_t canvas_first;            /* (gfx.h) */
#define V3_CANVAS_BLOCK canvas_first
#else
#define V3_CANVAS_BLOCK V3_FH_ACTOR_FIRST
#endif

void mask_clear(const uint8_t *mask, uint8_t *canvas, uint16_t n, uint8_t bit);   /* comp_rows.asm */

uint8_t v3_actor_mask(uint16_t canvas_offset, uint8_t width, uint8_t height,
                      int16_t sx, int16_t sy)
{
  uint8_t saved4,saved5,saved6;
  uint16_t col,canvas,row0,n;
  int16_t x,rows;
  if ((uint32_t)canvas_offset+(uint16_t)width*height > 0x4000UL) return 0;
  if (!width || !height) return 1;
  row0=0;                               /* the rows on screen (0-199), once for all columns */
  if (sy<0) {
    if (sy<=-(int16_t)height) return 1;
    row0=(uint16_t)-sy;
  }
  if (sy>=200) return 1;
  rows=(int16_t)height-(int16_t)row0;
  if ((int16_t)sy+(int16_t)row0+rows>200) rows=200-(int16_t)sy-(int16_t)row0;
  n=(uint16_t)rows;
  saved4=MAP_MMU(SLOT_DATA0) & 0x3F; saved5=MAP_MMU(SLOT_DATA1) & 0x3F; saved6=MAP_MMU(SLOT_DATA2) & 0x3F;
  MAP_MMU(SLOT_DATA0)=V3_VISIBLE_MASK;
  MAP_MMU(SLOT_DATA1)=V3_CANVAS_BLOCK;
  MAP_MMU(SLOT_DATA2)=V3_CANVAS_BLOCK+1;
  canvas=canvas_offset;
  for(col=0;col<width;++col) {
    x=sx+(int16_t)col;
    if (x>=0 && x<320)
      mask_clear((const uint8_t *)0x8000+(uint16_t)(x >> 3)*200+(uint16_t)((int16_t)sy+(int16_t)row0),
                 (uint8_t *)0xa000+canvas+row0,n,(uint8_t)(0x80 >> (x & 7)));
    canvas+=height;
  }
  MAP_MMU(SLOT_DATA0)=saved4; MAP_MMU(SLOT_DATA1)=saved5; MAP_MMU(SLOT_DATA2)=saved6;
  return 1;
}
