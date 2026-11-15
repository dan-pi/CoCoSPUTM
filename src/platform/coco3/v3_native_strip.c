#include "v3_native_strip.h"

uint16_t v3_native_image(const uint8_t *src, uint16_t len, uint8_t height, uint8_t *out)
{
  uint16_t pos = 0, remaining, written = 0;
  uint8_t x = 0, y = 0;
  if (!height) return 0;
  remaining = (uint16_t)height * 8;
  while (remaining) {
    uint8_t op, count, pair = 0, phase = 0, mode, color;
    if (pos >= len) return 0;
    op = src[pos++] ^ 0xff;
    mode = (op & 0x80) ? ((op & 0x40) ? 2 : 1) : 0;
    count = mode ? (op & 0x3f) : (op >> 4);
    color = op & 15;
    if (mode == 2) {
      if (pos >= len) return 0;
      pair = src[pos++] ^ 0xff;
    }
    if (!count) {
      if (pos >= len) return 0;
      count = src[pos++] ^ 0xff;
      if (!count) return 0;
    }
    while (count && remaining) {
      uint16_t at = (uint16_t)y * 4 + (x >> 1);
      uint8_t c = color;
      if (mode == 2) c = (phase & 1) ? (pair & 15) : (pair >> 4);
      else if (mode == 1) {
        if (!x) c = 0;
        else if (x & 1) c = out[at] >> 4;
        else c = out[at - 1] & 15;
      }
      if (x & 1) out[at] = (out[at] & 0xf0) | c;
      else out[at] = c << 4;
      --count; --remaining; ++phase; ++written;
      if (++y == height) { y = 0; ++x; }
    }
  }
  (void)written;
  return pos;
}

uint16_t v3_native_mask(const uint8_t *src, uint16_t len, uint8_t height, uint8_t *out)
{
  uint16_t pos = 0;
  uint8_t y = 0;
  if (!height) return 0;
  while (y < height) {
    uint8_t op, count, value = 0;
    if (pos >= len) return 0;
    op = src[pos++] ^ 0xff;
    count = op & 0x7f;
    if (!count) return 0;
    if (op & 0x80) {
      if (pos >= len) return 0;
      value = src[pos++] ^ 0xff;
    }
    while (count && y < height) {
      if (!(op & 0x80)) {
        if (pos >= len) return 0;
        value = src[pos++] ^ 0xff;
      }
      out[y++] = value;
      --count;
    }
  }
  return pos;
}

static uint16_t v3_le_word(const uint8_t *p)
{
  return (uint16_t)(p[0] ^ 0xff) | ((uint16_t)(p[1] ^ 0xff) << 8);
}

uint8_t v3_native_room_strip(const uint8_t *room, uint16_t len, uint16_t strip,
                             uint16_t *image_offset, uint16_t *mask_offset,
                             uint8_t *height)
{
  uint16_t width, h, image, image_len, table, relative, mask;
  if (len < 12) return 0;
  width = v3_le_word(room + 4);
  h = v3_le_word(room + 6);
  image = v3_le_word(room + 10);
  if (!width || (width & 7) || !h || h > 200 || strip >= (width >> 3)) return 0;
  if (image > len - 2) return 0;
  image_len = v3_le_word(room + image);
  if (image_len < 2 || image_len > len - image) return 0;
  if (strip >= (image_len - 2) / 2) return 0;
  table = image + 2 + strip * 2;
  relative = v3_le_word(room + table);
  if (relative >= image_len || relative < 2 + (width >> 2)) return 0;
  *image_offset = image + relative;
  *mask_offset = 0;
  mask = image + image_len;
  if (mask <= len - 2 && strip < (len - mask) / 2) {
    relative = v3_le_word(room + mask + strip * 2);
    if (relative && relative < len - mask) *mask_offset = mask + relative;
  }
  *height = (uint8_t)h;
  return 1;
}
