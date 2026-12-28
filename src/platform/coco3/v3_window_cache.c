/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "v3_window_cache.h"
#define INVALID_STRIP 0xffffu
#define WINDOW_SIZE 48u
#define VIEW_SIZE 40u
#define MARGIN 4u
static uint16_t window_start(const v3_window_cache *c)
{
  uint16_t start=c->view_left > MARGIN ? c->view_left-MARGIN : 0u;
  if (c->room_strips > WINDOW_SIZE && start > c->room_strips-WINDOW_SIZE)
    start=c->room_strips-WINDOW_SIZE;
  return start;
}
static uint16_t window_end(const v3_window_cache *c, uint16_t start)
{
  return (uint16_t)(c->room_strips-start) < WINDOW_SIZE ? c->room_strips : start+WINDOW_SIZE;
}
static uint16_t view_end(const v3_window_cache *c)
{
  return (uint16_t)(c->room_strips-c->view_left) < VIEW_SIZE ? c->room_strips : c->view_left+VIEW_SIZE;
}
uint8_t v3_cache_init(v3_window_cache *c, uint8_t block, uint16_t offset,
                      uint16_t len, uint16_t strips, uint8_t *scratch,
                      uint16_t capacity, uint8_t *image, uint8_t *mask)
{
  uint8_t i;
  if (!strips || block>=0x40 || offset>=0x2000 || !len || !capacity) return 0;
  for(i=0;i<48;++i)c->tags[i]=INVALID_STRIP;
  c->block=block; c->offset=offset; c->len=len; c->room_strips=strips;
  c->scratch=scratch; c->capacity=capacity; c->image=image; c->mask=mask;
  c->view_left=0; c->active=0; c->pending=INVALID_STRIP;
  return 1;
}
void v3_cache_view(v3_window_cache *c, uint16_t left)
{
  uint16_t max=c->room_strips>VIEW_SIZE ? c->room_strips-VIEW_SIZE : 0u;
  uint16_t start,end;
  c->view_left=left>max ? max : left;
  start=window_start(c);end=window_end(c,start);
  if(c->active && (c->pending<start || c->pending>=end)) {
    c->active=0; c->pending=INVALID_STRIP;
  }
}
uint8_t v3_cache_view_ready(const v3_window_cache *c)
{
  uint16_t i,end=view_end(c);
  const uint16_t *t;
  uint8_t slot=(uint8_t)(c->view_left%WINDOW_SIZE);
  t=c->tags+slot;   /* (a running slot: no modulo a strip) */
  for(i=c->view_left;i<end;++i) {
    if(*t!=i)return 0;
    if(++slot==WINDOW_SIZE){slot=0;t=c->tags;} else ++t;
  }
  return 1;
}
uint8_t v3_cache_step(v3_window_cache *c, uint16_t budget)
{
  uint16_t i,start,end,first,last;
  uint8_t pass,status,slot;
  if(c->active) {
    status=v3_window_step(&c->job,budget);
    if(!status) {c->active=0;c->pending=INVALID_STRIP;return 0;}
    if(status==1)return 1;
    c->tags[c->pending%WINDOW_SIZE]=c->pending;
    c->active=0;c->pending=INVALID_STRIP;
    return 1;
  }
  start=window_start(c);end=window_end(c,start);
  /* Visible strips first; then the margins. */
  for(pass=0;pass<2;++pass) {
    first=pass ? start : c->view_left;
    last=pass ? end : view_end(c);
    slot=(uint8_t)(first%WINDOW_SIZE);
    for(i=first;i<last;++i,slot=(uint8_t)(slot+1==WINDOW_SIZE?0:slot+1)) {
      if(c->tags[slot]==i)continue;
      c->tags[slot]=INVALID_STRIP;
      if(!v3_window_begin(&c->job,c->block,c->offset,c->len,i,slot,
                          c->scratch,c->capacity,c->image,c->mask))return 0;
      c->pending=i;c->active=1;
      return 1;
    }
  }
  return 2;
}
