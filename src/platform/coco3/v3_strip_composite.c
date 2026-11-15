#include "v3_strip_composite.h"
#include "map.h"
#include "v3_fullheight_map.h"
#ifndef V3_COMP_READ
#define V3_COMP_READ(at) (((const uint8_t *)0x8000)[at])
#endif
#ifndef V3_COMP_WRITE
#define V3_COMP_WRITE(at,value) (((uint8_t *)0xa000)[at]=(value))
#endif
#define V3_COMPOSITE V3_FH_COMPOSITE_FIRST
#define V3_BITMAP V3_FH_BITMAP_FIRST
#define V3_MASK V3_FH_ROOM_MASK_FIRST
#define V3_VIEW_MASK V3_FH_VIEW_MASK

static uint16_t upper(uint8_t strip) { return (uint16_t)(strip & 15)*512; }
static uint16_t lower(uint8_t strip) { return (uint16_t)(strip >= 28 ? strip-28 : strip)*288; }

uint8_t v3_composite_copy_strip(uint8_t room_slot, uint8_t composite_slot)
{
  uint8_t save4,save5;
  uint16_t src,dst,n;
  if (room_slot>=48 || composite_slot>=48) return 0;
  save4=MAP_MMU(SLOT_DATA0); save5=MAP_MMU(SLOT_DATA1);
  MAP_MMU(SLOT_DATA0)=V3_BITMAP+(room_slot >> 4);
  MAP_MMU(SLOT_DATA1)=V3_COMPOSITE+(composite_slot >> 4);
  src=upper(room_slot); dst=upper(composite_slot);
  for(n=0;n<512;++n) V3_COMP_WRITE(dst++,V3_COMP_READ(src++));
  MAP_MMU(SLOT_DATA0)=V3_BITMAP+3+(room_slot>=28);
  MAP_MMU(SLOT_DATA1)=V3_COMPOSITE+3+(composite_slot>=28);
  src=lower(room_slot); dst=lower(composite_slot);
  for(n=0;n<288;++n) V3_COMP_WRITE(dst++,V3_COMP_READ(src++));
  MAP_MMU(SLOT_DATA0)=save4; MAP_MMU(SLOT_DATA1)=save5;
  return 1;
}

uint8_t v3_view_mask_copy(uint8_t room_slot)
{
  uint8_t save4,save5,slot,col,block;
  uint16_t src,dst=0,row;
  if (room_slot>=48) return 0;
  save4=MAP_MMU(SLOT_DATA0); save5=MAP_MMU(SLOT_DATA1);
  MAP_MMU(SLOT_DATA1)=V3_VIEW_MASK;
  slot=room_slot;
  for(col=0;col<40;++col) {
    src=(uint16_t)slot*200;
    block=V3_MASK+(uint8_t)(src >> 13);
    src &= 0x1fff;
    MAP_MMU(SLOT_DATA0)=block;
    for(row=0;row<200;++row) {
      V3_COMP_WRITE(dst++,V3_COMP_READ(src++));
      if(src==0x2000) {src=0;MAP_MMU(SLOT_DATA0)=++block;}
    }
    if(++slot==48) slot=0;
  }
  MAP_MMU(SLOT_DATA0)=save4; MAP_MMU(SLOT_DATA1)=save5;
  return 1;
}

uint8_t v3_composite_restore(uint8_t composite_slot, uint8_t view_column,
                             uint8_t source_y, uint8_t screen_y, uint8_t rows,
                             uint8_t screen_block, uint8_t xoff)
{
  uint8_t save4,save5,source_block,dest_block, i;
  uint16_t src,dst,n,byte_x;
  byte_x=(uint16_t)xoff+(uint16_t)view_column*4;
  if (composite_slot>=48 || view_column>=40 ||
      (screen_block!=0 && screen_block!=7) || byte_x+4>256 ||
      (uint16_t)source_y+rows>200 || (uint16_t)screen_y+rows>200) return 0;
  if (!rows) return 1;
  save4=MAP_MMU(SLOT_DATA0); save5=MAP_MMU(SLOT_DATA1);
  source_block=0xff; dest_block=0xff;
  for(i=0;i<rows;++i) {
    uint8_t sy=source_y+i, dy=screen_y+i, block;
    if (sy<128) {block=V3_COMPOSITE+(composite_slot >> 4); src=upper(composite_slot)+(uint16_t)sy*4;}
    else {block=V3_COMPOSITE+3+(composite_slot>=28); src=lower(composite_slot)+(uint16_t)(sy-128)*4;}
    if(block!=source_block) {MAP_MMU(SLOT_DATA0)=block;source_block=block;}
    block=screen_block+(dy >> 5);
    if(block!=dest_block) {MAP_MMU(SLOT_DATA1)=block;dest_block=block;}
    dst=(uint16_t)(dy & 31)*256+byte_x;
    for(n=0;n<4;++n) V3_COMP_WRITE(dst++,V3_COMP_READ(src++));
  }
  MAP_MMU(SLOT_DATA0)=save4; MAP_MMU(SLOT_DATA1)=save5;
  return 1;
}
