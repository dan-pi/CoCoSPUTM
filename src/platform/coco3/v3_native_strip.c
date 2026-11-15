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
