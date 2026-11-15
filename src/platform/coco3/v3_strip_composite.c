#include "v3_strip_composite.h"
#include "map.h"
#ifndef V3_COMP_READ
#define V3_COMP_READ(at) (((const uint8_t *)0x8000)[at])
#endif
#ifndef V3_COMP_WRITE
#define V3_COMP_WRITE(at,value) (((uint8_t *)0xa000)[at]=(value))
#endif
#define V3_COMPOSITE 0x0e
#define V3_BITMAP 0x13
#define V3_MASK 0x2a
#define V3_VIEW_MASK 0x2c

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
