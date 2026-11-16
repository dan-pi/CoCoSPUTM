#include "v3_fullheight_renderer.h"
#include "map.h"
#include "memmap.h"

uint8_t v3_renderer_room_slot(v3_fullheight_renderer *r, uint8_t slot)
{
  uint8_t saved, block;
  uint16_t offset, length, width, height;
  const uint8_t *header;
  block=BLK_HEAP_FIRST+(slot >> 5);
  offset=(uint16_t)(slot & 31)*256;
  saved=MAP_MMU(SLOT_DATA0);
  MAP_MMU(SLOT_DATA0)=block;
  header=(const uint8_t *)0x8000+offset;
#if defined(SCUMM_V3_NATIVE_LFL) || defined(SCUMM_V3_FH_LIVE)
  length=((uint16_t)header[0]<<8)|header[1];
  width=((uint16_t)header[4]<<8)|header[5];
  height=((uint16_t)header[6]<<8)|header[7];
#else
  length=(uint16_t)header[0]|((uint16_t)header[1]<<8);
  width=(uint16_t)header[4]|((uint16_t)header[5]<<8);
  height=(uint16_t)header[6]|((uint16_t)header[7]<<8);
#endif
  MAP_MMU(SLOT_DATA0)=saved;
  if (length<29 || width<320 || (width & 7) || !height || height>200 ||
      (slot && length>(uint16_t)(0u-((uint16_t)slot << 8)))) return 0;
  return v3_renderer_room(r,block,offset,length,width >> 3);
}
