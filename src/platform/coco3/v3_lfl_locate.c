/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "v3_lfl_locate.h"
uint8_t v3_lfl_locate_offset(uint8_t file, uint16_t target, void *context,
                             v3_lfl_read_fn read, v3_lfl_length_fn length,
                             v3_lfl_location *result)
{
  uint8_t header[4];
  uint16_t chunk;
  uint32_t file_size,at=0;
  if (!read || !length || !result || !length(context,file,&file_size)) return 0;
  while(at <= target) {
    if(at > file_size || file_size-at < 4 ||
       !read(context,file,at,header,4) ||
       !v3_lfl_resource_size(header,file_size-at,&chunk)) return 0;
    if(at==target) {
      result->file=file;result->offset=target;result->length=chunk;
      return 1;
    }
    at+=chunk;
  }
  return 0;
}

uint8_t v3_lfl_locate(const uint8_t *index, uint16_t index_len,
                      uint8_t kind, uint8_t id, void *context,
                      v3_lfl_read_fn read, v3_lfl_length_fn length,
                      v3_lfl_location *result)
{
  uint8_t file; uint16_t target;
  if (!v3_lfl_index_find(index,index_len,kind,id,&file,&target)) return 0;
  return v3_lfl_locate_offset(file,target,context,read,length,result);
}
