#include "v3_lfl_banked.h"
#include "map.h"

#ifndef V3_READ
#define V3_READ(offset) (((const uint8_t *)0x8000)[offset])
#endif
#ifndef V3_WRITE
#define V3_WRITE(offset,value) (((uint8_t *)0x8000)[offset]=(value))
#endif
#define V3_BLOCK_SIZE 0x2000u

uint8_t v3_lfl_copy(uint8_t block, uint16_t offset, uint8_t *dst, uint16_t len)
{
  uint8_t saved;
  uint16_t available, n;
  uint32_t last;
  if (block >= 0x40 || offset >= V3_BLOCK_SIZE) return 0;
  if (!len) return 1;
  last = (uint32_t)offset + len - 1;
  if ((uint32_t)block + (last >> 13) >= 0x40) return 0;
  saved = MAP_MMU(SLOT_DATA0);
  while (len) {
    MAP_MMU(SLOT_DATA0) = block;
    available = V3_BLOCK_SIZE - offset;
    n = len < available ? len : available;
    len -= n;
    while (n--) *dst++ = V3_READ(offset++);
    offset = 0;
    ++block;
  }
  MAP_MMU(SLOT_DATA0) = saved;
  return 1;
}

uint8_t v3_lfl_xor_inplace(uint8_t block, uint16_t offset, uint16_t len)
{
  uint8_t saved;
  uint32_t last;
  if (block >= 0x40 || offset >= V3_BLOCK_SIZE) return 0;
  if (!len) return 1;
  last = (uint32_t)offset + len - 1;
  if ((uint32_t)block + (last >> 13) >= 0x40) return 0;
  saved = MAP_MMU(SLOT_DATA0);
  MAP_MMU(SLOT_DATA0) = block;
  while (len--) {
    uint8_t value = V3_READ(offset) ^ 0xff;
    V3_WRITE(offset,value);
    if (++offset == V3_BLOCK_SIZE && len) {
      offset=0; MAP_MMU(SLOT_DATA0)=++block;
    }
  }
  MAP_MMU(SLOT_DATA0) = saved;
  return 1;
}
