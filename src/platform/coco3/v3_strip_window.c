#include "v3_strip_window.h"
#include "map.h"
#include "v3_fullheight_map.h"
#ifndef V3_WINDOW_WRITE
#define V3_WINDOW_WRITE(at, value) (((uint8_t *)0x8000)[at] = (value))
#endif
#define V3_ROOM_BITMAP V3_FH_BITMAP_FIRST
#define V3_ROOM_MASK V3_FH_ROOM_MASK_FIRST
#define V3_WINDOW_STRIPS V3_FH_WINDOW_STRIPS

uint8_t v3_strip_window_store(uint8_t slot, uint8_t height,
                              const uint8_t *image, const uint8_t *mask)
{
  uint8_t saved, row, byte, block;
  uint16_t at;
  if (slot >= V3_WINDOW_STRIPS || !height || height > 200) return 0;
  saved=MAP_MMU(SLOT_DATA0);
  block=V3_ROOM_BITMAP+(slot >> 4);
  MAP_MMU(SLOT_DATA0)=block;
  at=(uint16_t)(slot & 15)*512;
  for (row=0;row<128;++row) {
    for (byte=0;byte<4;++byte) {
      uint8_t c=0;
      if (row<height) c=*image++;
      V3_WINDOW_WRITE(at++,c);
    }
  }
  block=V3_ROOM_BITMAP+3+(slot>=28);
  MAP_MMU(SLOT_DATA0)=block;
  at=(uint16_t)(slot>=28 ? slot-28 : slot)*288;
  for (row=128;row<200;++row) {
    for (byte=0;byte<4;++byte) {
      uint8_t c=0;
      if (row<height) c=*image++;
      V3_WINDOW_WRITE(at++,c);
    }
  }
  at=(uint16_t)slot*200;
  block=V3_ROOM_MASK+(uint8_t)(at >> 13);
  at &= 0x1fff;
  MAP_MMU(SLOT_DATA0)=block;
  for (row=0;row<200;++row) {
    uint8_t c=0;
    if (row<height) c=*mask++;
    V3_WINDOW_WRITE(at++,c);
    if (at == 0x2000) { at=0; MAP_MMU(SLOT_DATA0)=++block; }
  }
  MAP_MMU(SLOT_DATA0)=saved;
  return 1;
}
