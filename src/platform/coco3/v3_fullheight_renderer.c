#include "v3_fullheight_renderer.h"
#include "v3_strip_composite.h"

uint8_t v3_renderer_init(v3_fullheight_renderer *r, uint8_t block,
                         uint16_t offset, uint16_t len, uint16_t strips,
                         uint8_t *scratch, uint16_t capacity,
                         uint8_t *image, uint8_t *mask)
{
  r->ready=0; r->build_column=0; r->composed_left=0;
  /* The compositor currently fills a complete 40-strip viewport. */
  if (strips<40 || !scratch || !image || !mask) return 0;
  return v3_cache_init(&r->cache,block,offset,len,strips,scratch,capacity,image,mask);
}

void v3_renderer_view(v3_fullheight_renderer *r, uint16_t left)
{
  uint16_t old_left=r->cache.view_left;
  v3_cache_view(&r->cache,left);
  if (r->cache.view_left!=old_left) v3_renderer_invalidate(r);
}

void v3_renderer_invalidate(v3_fullheight_renderer *r)
{
  r->ready=0;
  r->build_column=0;
}

uint8_t v3_renderer_step(v3_fullheight_renderer *r, uint16_t budget)
{
  uint8_t status, slot;
  if (r->ready) return 2;
  if (!v3_cache_view_ready(&r->cache)) {
    status=v3_cache_step(&r->cache,budget);
    if (!status) return 0;
    return 1;
  }
  slot=(uint8_t)((r->cache.view_left+r->build_column)%48u);
  if (!v3_view_mask_copy_strip(slot,r->build_column) ||
      !v3_composite_copy_strip(slot,slot)) return 0;
  if (++r->build_column<40) return 1;
  r->composed_left=r->cache.view_left;
  r->ready=1;
  return 2;
}

uint8_t v3_renderer_draw(v3_fullheight_renderer *r, uint8_t screen_block,
                         uint8_t xoff, uint8_t screen_y, uint8_t rows)
{
  return v3_renderer_restore(r,0,40,0,screen_y,rows,screen_block,xoff);
}
