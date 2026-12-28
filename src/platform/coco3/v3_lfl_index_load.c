/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "v3_lfl_index_load.h"
uint8_t v3_lfl_index_load(void *source_context, v3_lfl_read_fn read,
                          v3_lfl_length_fn length, void *sink_context,
                          v3_lfl_index_sink_fn sink, uint8_t *scratch,
                          uint16_t scratch_size, uint16_t max_objects,
                          uint16_t max_tables, uint16_t *objects,
                          uint16_t *tables_size)
{
  uint32_t size, object_bytes, table_bytes, at, zero = 0;
  uint16_t count, done, chunk;
  uint8_t header[4], section;
  if(!read || !length || !sink || !scratch || !scratch_size || !objects || !tables_size) return 0;
  if(!length(source_context,0,&size) || size<4 ||
     !read(source_context,0,zero,header,4)) return 0;  /* (a variable: CMOC drops two argument bytes pushing constants for a long through a pointer, with -fomit-frame-pointer) */
  if(header[0]!=0 || header[1]!=1) return 0;
  count=(uint16_t)header[2]|((uint16_t)header[3]<<8);
  if(count>max_objects) return 0;
  object_bytes=(uint32_t)count*4;
  if(object_bytes>size-4) return 0;
  table_bytes=size-4-object_bytes;
  if(table_bytes>max_tables || table_bytes<4) return 0;
  for(section=0;section<2;++section) {
    uint16_t n=(uint16_t)(section ? table_bytes : object_bytes);
    at=4; if(section) at+=object_bytes;
    done=0;
    while(done<n) {
      chunk=n-done;
      if(chunk>scratch_size) chunk=scratch_size;
      if(!read(source_context,0,at+done,scratch,chunk) ||
         !sink(sink_context,section,done,scratch,chunk)) return 0;
      done+=chunk;
    }
  }
  *objects=count;*tables_size=(uint16_t)table_bytes;
  return 1;
}
