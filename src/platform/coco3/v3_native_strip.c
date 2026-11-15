#include "v3_native_strip.h"

uint8_t v3_native_image_begin(v3_image_job *j, const uint8_t *src,
                              uint16_t len, uint8_t height, uint8_t *out)
{
  if (!height || height > 200) return 0;
  j->src=src; j->out=out; j->len=len; j->pos=0;
  j->remaining=(uint16_t)height*8; j->height=height;
  j->x=0; j->y=0; j->count=0; j->pair=0; j->phase=0;
  j->mode=0; j->color=0;
  return 1;
}

uint8_t v3_native_image_step(v3_image_job *j, uint16_t budget)
{
  if (!budget) return j->remaining ? 1 : 2;
  while (j->remaining && budget) {
    uint16_t at;
    uint8_t c;
    if (!j->count) {
      uint8_t op;
      if (j->pos >= j->len) return 0;
      op=j->src[j->pos++] ^ 0xff;
      j->mode=(op & 0x80) ? ((op & 0x40) ? 2 : 1) : 0;
      j->count=j->mode ? (op & 0x3f) : (op >> 4);
      j->color=op & 15; j->phase=0;
      if (j->mode == 2) {
        if (j->pos >= j->len) return 0;
        j->pair=j->src[j->pos++] ^ 0xff;
      }
      if (!j->count) {
        if (j->pos >= j->len) return 0;
        j->count=j->src[j->pos++] ^ 0xff;
        if (!j->count) return 0;
      }
    }
    at=(uint16_t)j->y*4+(j->x >> 1); c=j->color;
    if (j->mode == 2) c=(j->phase & 1) ? (j->pair & 15) : (j->pair >> 4);
    else if (j->mode == 1) {
      if (!j->x) c=0;
      else if (j->x & 1) c=j->out[at] >> 4;
      else c=j->out[at-1] & 15;
    }
    if (j->x & 1) j->out[at]=(j->out[at] & 0xf0) | c;
    else j->out[at]=c << 4;
    --j->count; --j->remaining; --budget; ++j->phase;
    if (++j->y == j->height) { j->y=0; ++j->x; }
  }
  return j->remaining ? 1 : 2;
}

uint16_t v3_native_image(const uint8_t *src, uint16_t len, uint8_t height, uint8_t *out)
{
  v3_image_job job;
  if (!v3_native_image_begin(&job,src,len,height,out)) return 0;
  if (v3_native_image_step(&job,1600) != 2) return 0;
  return job.pos;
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
