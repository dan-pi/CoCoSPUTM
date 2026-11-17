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

/* v3_native_image_step is native_img.asm (6809). */

uint16_t v3_native_image(const uint8_t *src, uint16_t len, uint8_t height, uint8_t *out)
{
  v3_image_job job;
  if (!v3_native_image_begin(&job,src,len,height,out)) return 0;
  if (v3_native_image_step(&job,1600) != 2) return 0;
  return job.pos;
}

#ifndef SCUMM_V3_NATIVE_LFL            /* (native: mask_dec.asm, the same) */
uint16_t v3_native_mask(const uint8_t *src, uint16_t len, uint8_t height, uint8_t *out)
{
  uint16_t pos = 0;
  uint8_t y = 0;
  if (!height) return 0;
  while (y < height) {
    uint8_t op, count, value = 0;
    if (pos >= len) return 0;
    op = src[pos++];
    count = op & 0x7f;
    if (!count) return 0;
    if (op & 0x80) {
      if (pos >= len) return 0;
      value = src[pos++];
    }
    while (count && y < height) {
      if (!(op & 0x80)) {
        if (pos >= len) return 0;
        value = src[pos++];
      }
      out[y++] = value;
      --count;
    }
  }
  return pos;
}
#endif

static uint16_t v3_le_word(const uint8_t *p)
{
  return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

