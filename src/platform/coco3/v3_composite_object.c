#include "v3_strip_composite.h"
#include "map.h"
#include "v3_fullheight_map.h"
#define V3_COMPOSITE V3_FH_COMPOSITE_FIRST
#define V3_COMP_WRITE(at,value) (((uint8_t *)0xa000)[at]=(value))
static uint16_t upper(uint8_t strip) { return (uint16_t)(strip & 15)*512; }
static uint16_t lower(uint8_t strip) { return (uint16_t)(strip >= 28 ? strip-28 : strip)*288; }

uint8_t v3_composite_object_strip(uint8_t slot, int16_t y, uint8_t height,
                                  const uint8_t *image, uint8_t transparent)
{
  uint8_t saved, mapped=0xff, row, byte;
  if (slot>=48 || !image || (transparent>15 && transparent!=255)) return 0;
  saved=MAP_MMU(SLOT_DATA1);
  for (row=0;row<height;++row) {
    int16_t sy=y+row;
    if (sy>=0 && sy<200) {
      uint8_t block;
      uint16_t at;
      if (sy<128) {
        block=V3_COMPOSITE+(slot >> 4);
        at=upper(slot)+(uint16_t)sy*4;
      } else {
        block=V3_COMPOSITE+3+(slot>=28);
        at=lower(slot)+(uint16_t)(sy-128)*4;
      }
      if (block!=mapped) { MAP_MMU(SLOT_DATA1)=block; mapped=block; }
      for (byte=0;byte<4;++byte) {
        uint8_t value=image[(uint16_t)row*4+byte];
        if (transparent!=255) {
          uint8_t old=((const uint8_t *)0xa000)[at];
          if ((value >> 4)==transparent) value=(value & 15)|(old & 0xf0);
          if ((value & 15)==transparent) value=(value & 0xf0)|(old & 15);
        }
        V3_COMP_WRITE(at++,value);
      }
    }
  }
  MAP_MMU(SLOT_DATA1)=saved;
  return 1;
}

