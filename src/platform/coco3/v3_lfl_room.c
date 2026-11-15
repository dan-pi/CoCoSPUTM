#include "v3_lfl_room.h"
#include "v3_lfl_banked.h"
#include "v3_native_strip.h"

/* Copy from a resource-relative offset without assuming a fixed MMU mapping. */
static uint8_t lfl_read(uint8_t block, uint16_t offset, uint16_t length,
                        uint16_t at, uint8_t *dst, uint16_t count)
{
  uint32_t absolute;
  if (at > length || count > length - at) return 0;
  absolute = (uint32_t)offset + at;
  if ((uint32_t)block + (absolute >> 13) >= 0x40) return 0;
  return v3_lfl_copy((uint8_t)(block + (absolute >> 13)),
                     (uint16_t)(absolute & 0x1fff), dst, count);
}

static uint8_t lfl_word(uint8_t block, uint16_t offset, uint16_t len,
                        uint16_t at, uint16_t *word)
{
  uint8_t b[2];
  if (!lfl_read(block, offset, len, at, b, 2)) return 0;
  *word = (uint16_t)(b[0] ^ 0xff) | ((uint16_t)(b[1] ^ 0xff) << 8);
  return 1;
}

uint8_t v3_lfl_decode_room_strip(uint8_t block, uint16_t offset, uint16_t len,
                                 uint16_t strip, uint8_t *scratch, uint16_t capacity,
                                 uint8_t *image, uint8_t *mask, uint8_t *height)
{
  uint16_t w, h, base, size, rel, plane, at, n, limit, next;
  uint8_t y;
  if (offset >= 0x2000 || !capacity || len < 12) return 0;
  if (!lfl_word(block,offset,len,4,&w) || !lfl_word(block,offset,len,6,&h) ||
      !lfl_word(block,offset,len,10,&base)) return 0;
  if (!w || (w & 7) || !h || h > 200 || strip >= (w >> 3)) return 0;
  if (!lfl_word(block,offset,len,base,&size) || size < 2 || size > len - base) return 0;
  if (strip >= (size - 2) / 2 || !lfl_word(block,offset,len,base + 2 + strip * 2,&rel)) return 0;
  if (rel >= size || rel < 2 + (w >> 2)) return 0;
  at = base + rel;
  limit = size - rel;
  n = limit;
  /* The next offset bounds most strips; retry if streams overlap. */
  if (strip + 1 < (w >> 3) &&
      lfl_word(block,offset,len,base + 4 + strip * 2,&next) &&
      next > rel && next <= size) n = next - rel;
  if (n > capacity) n = capacity;
  if (!lfl_read(block,offset,len,at,scratch,n)) return 0;
  if (!v3_native_image(scratch,n,(uint8_t)h,image)) {
    uint16_t retry = limit > capacity ? capacity : limit;
    if (retry <= n || !lfl_read(block,offset,len,at,scratch,retry) ||
        !v3_native_image(scratch,retry,(uint8_t)h,image)) return 0;
  }
  for (y=0; y<h; ++y) mask[y]=0;
  plane = base + size;
  if (plane <= len - 2 && strip < (len - plane) / 2) {
    if (!lfl_word(block,offset,len,plane + strip * 2,&rel)) return 0;
    if (rel && rel < len - plane) {
      at = plane + rel;
      n = len - at;
      if (n > capacity) n = capacity;
      if (!lfl_read(block,offset,len,at,scratch,n) || !v3_native_mask(scratch,n,(uint8_t)h,mask)) return 0;
    }
  }
  *height = (uint8_t)h;
  return 1;
}
