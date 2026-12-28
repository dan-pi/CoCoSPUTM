/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "v3_lfl_index.h"
static uint16_t read_le16(const uint8_t *p)
{
  return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}
uint8_t v3_lfl_tables_find(const uint8_t *tables, uint16_t len, uint8_t kind,
                           uint8_t id, uint8_t *file, uint16_t *offset)
{
  uint16_t p=0, count, room_at, offset_at;
  uint8_t table;
  if (kind>V3_LFL_SOUND) return 0;
  for(table=0;table<=kind;++table) {
    if(p>=len) return 0;
    count=tables[p++];
    if(count>(len-p)/3) return 0;
    room_at=p; offset_at=p+count;
    if(table==kind) {
      uint8_t f;
      if(id>=count) return 0;
      f=kind==V3_LFL_ROOM ? id : tables[room_at+id];
      if(!f || f==0xff) return 0;
      *file=f;
      *offset=kind==V3_LFL_ROOM ? 0u : read_le16(tables+offset_at+2*(uint16_t)id);
      return 1;
    }
    p+=3*count;
  }
  return 0;
}
uint8_t v3_lfl_index_find(const uint8_t *index, uint16_t len, uint8_t kind,
                          uint8_t id, uint8_t *file, uint16_t *offset)
{
  uint16_t objects, p;
  if (len < 4 || read_le16(index)!=0x0100) return 0;
  objects=read_le16(index+2);
  if (objects>(len-4)/4) return 0;
  p=4+objects*4;
  return v3_lfl_tables_find(index+p,len-p,kind,id,file,offset);
}
uint8_t v3_lfl_resource_size(const uint8_t *header, uint32_t file_remaining,
                             uint16_t *length)
{
  uint16_t n;
  if(file_remaining<4) return 0;
  n=read_le16(header);
  if(n<4 || (uint32_t)n>file_remaining) return 0;
  *length=n;
  return 1;
}
