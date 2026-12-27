/* Monkey Island's files (SCUMM v4), read as they are on the disks: 000.LFL
 * (file 0, not scrambled) and DISKnn.LEC (file nn).  Plain C with no engine
 * types, so tests/coco3/test_v4lec.py runs the same code on the PC.
 *
 * A block is u32 size (header included), two letters.  A .LEC is an "LE" of an
 * "FO" (u8 count, then room u8 and u32 offset of its "LF") and the "LF"s:
 * u16 room, then the room's "RO".  000.LFL's "0R" gives each room's disk;
 * "0S", "0N" and "0C" give each script, sound and costume as (room u8, u32
 * offset from that room's "RO"); "0O" is the objects, 4 bytes each.
 *
 * The including file gives:
 *   V4_READ(file, at, dst, n)   n decoded bytes of a file; 0 if it won't read
 *   V4_TAB_GET(at, dst, n)      the index tables (V4_TABLES bytes)
 *   V4_TAB_PUT(at, src, n)
 *   V4_OBJ_PUT(at, src, n)      the object records
 *   V4_OUT(at, src, n)          the resource being loaded, from its start
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. */
#pragma once

#include <stdint.h>

#define V4_ROOMS 100
#define V4_IDS 200                  /* scripts, sounds, costumes */
#define V4_OBJECTS 1000
#define V4_TABLES (V4_ROOMS + 3 * V4_IDS * 4)   /* disks, then room, u24 */
#define V4_SCRIPT 0
#define V4_SOUND 1
#define V4_COSTUME 2
#define V4_ROOM 3
#define V4_MAX_LENGTH 0xff00u
#define V4_CHUNK 64

/* the resource v4_find found */
static struct {
  uint8_t file, room;               /* (room: copy it without pictures) */
  uint32_t at, end;                 /* its block in the file */
  uint16_t length;                  /* as copied */
} v4_found;

static uint32_t v4_long(const uint8_t *p)
{
  return (uint32_t)(p[0] | ((uint16_t)p[1] << 8)) |
         ((uint32_t)(p[2] | ((uint16_t)p[3] << 8)) << 16);
}

static uint8_t v4_index_load(void)
{
  uint8_t b[V4_CHUNK], seen = 0, i;
  uint32_t at = 0;
  for (;;) {
    uint32_t size;
    uint16_t count, k, max, first, n;
    uint8_t kind;
    if (!V4_READ(0, at, b, 8)) break;              /* (the end) */
    size = v4_long(b);
    count = (uint16_t)(b[6] | ((uint16_t)b[7] << 8));
    if (size < 8) return 0;
    if (b[4] == '0' && b[5] == 'O') {
      if (count > V4_OBJECTS) return 0;
      for (k = 0; k < count; k = (uint16_t)(k + n)) {
        n = (uint16_t)(count - k);
        if (n > V4_CHUNK / 4) n = V4_CHUNK / 4;
        if (!V4_READ(0, at + 8 + (uint32_t)k * 4, b, (uint16_t)(n * 4))) return 0;
        V4_OBJ_PUT((uint16_t)(k * 4), b, (uint16_t)(n * 4));
      }
      seen |= 16;
    } else if (b[4] == '0') {
      kind = b[5] == 'S' ? V4_SCRIPT : b[5] == 'N' ? V4_SOUND : b[5] == 'C' ? V4_COSTUME : V4_ROOM;
      if (kind == V4_ROOM && b[5] != 'R') return 0;
      max = (uint16_t)V4_IDS;
      if (kind == V4_ROOM) max = (uint16_t)V4_ROOMS;
      if (count > max) return 0;
      first = (uint16_t)(V4_ROOMS + (uint16_t)kind * (V4_IDS * 4));
      if (kind == V4_ROOM) first = 0;
      /* 12 entries a read: each call has its own cost, whatever its size */
      for (k = 0; k < count; k = (uint16_t)(k + n)) {
        uint8_t *e = b;
        n = (uint16_t)(count - k);
        if (n > V4_CHUNK / 5) n = V4_CHUNK / 5;
        if (!V4_READ(0, at + 8 + (uint32_t)k * 5, b, (uint16_t)(n * 5))) return 0;
        for (i = 0; i < (uint8_t)n; ++i, e += 5) {
          if (kind == V4_ROOM) {
            V4_TAB_PUT((uint16_t)(k + i), e, 1);   /* the room's disk */
          } else {
            if (e[4]) e[0] = 0;                    /* (past 16M: none) */
            V4_TAB_PUT((uint16_t)(first + (k + i) * 4), e, 4);
          }
        }
      }
      for (i = 0; i < 4; ++i) b[i] = 0;
      for (; k < max; ++k) {
        uint16_t each = 4;
        if (kind == V4_ROOM) each = 1;
        V4_TAB_PUT((uint16_t)(first + k * each), b, each);
      }
      seen |= (uint8_t)(1 << kind);
    }
    at += size;
  }
  return (uint8_t)(seen == 31);
}

/* The offset of `room`'s "RO" in its disk's file (0: none); *disk is set. */
static uint32_t v4_room_start(uint8_t room, uint8_t *disk)
{
  uint8_t buf[V4_CHUNK], count, i, k, n;
  if (room >= V4_ROOMS) return 0;
  V4_TAB_GET(room, disk, 1);
  if (!*disk || !V4_READ(*disk, 12, &count, 1)) return 0;
  for (i = 0; i < count; i = (uint8_t)(i + n)) {
    const uint8_t *e = buf;
    n = (uint8_t)(count - i);
    if (n > V4_CHUNK / 5) n = V4_CHUNK / 5;
    if (!V4_READ(*disk, 13 + (uint32_t)i * 5, buf, (uint16_t)(n * 5))) return 0;
    for (k = 0; k < n; ++k, e += 5) {
      if (e[0] == room) return v4_long(e + 1) + 8;
    }
  }
  return 0;
}

/* The block header at `at`: its size, 0 unless its letters are t0 t1 (or
 * t0 is 0). */
static uint32_t v4_header(uint8_t file, uint32_t at, uint8_t *h, char t0, char t1)
{
  uint32_t size;
  if (!V4_READ(file, at, h, 6)) return 0;
  if (t0 && (h[4] != (uint8_t)t0 || h[5] != (uint8_t)t1)) return 0;
  size = v4_long(h);
  if (size < 6) size = 0;
  return size;
}

/* a room's blocks that go to memory: all but the picture and object images */
#define V4_KEPT(h) (!((h)[4] == 'B' && (h)[5] == 'M') && !((h)[4] == 'O' && (h)[5] == 'I'))

/* Find a resource: its length as v4_copy will write it, 0 if there is none
 * or it is too long. */
static uint16_t v4_find(uint8_t kind, uint8_t id)
{
  uint8_t h[6], e[4], room = id;
  uint32_t ro, at, size, total;
  v4_found.room = (uint8_t)(kind == V4_ROOM);
  if (kind != V4_ROOM) {
    if (id >= V4_IDS) return 0;
    V4_TAB_GET((uint16_t)(V4_ROOMS + (uint16_t)kind * (V4_IDS * 4) + (uint16_t)id * 4), e, 4);
    room = e[0];
    if (!room) return 0;
  }
  ro = v4_room_start(room, &v4_found.file);
  if (!ro) return 0;
  if (kind != V4_ROOM) {
    at = ro + (e[1] | ((uint32_t)(e[2] | ((uint16_t)e[3] << 8)) << 8));
    size = v4_header(v4_found.file, at, h, kind == V4_COSTUME ? 'C' : 'S',
                     kind == V4_SCRIPT ? 'C' : 'O');
    /* (the upgrade's Roland tracks are tagged RO) */
    if (!size || size > V4_MAX_LENGTH) return 0;
    v4_found.at = at;
    v4_found.length = (uint16_t)size;
    return v4_found.length;
  }
  size = v4_header(v4_found.file, ro, h, 'R', 'O');
  if (!size) return 0;
  v4_found.at = ro;
  v4_found.end = ro + size;
  total = 6;
  for (at = ro + 6; at < v4_found.end; at += size) {
    size = v4_header(v4_found.file, at, h, 0, 0);
    if (!size || size > v4_found.end - at) return 0;
    if (V4_KEPT(h)) total += size;
    if (total > V4_MAX_LENGTH) return 0;
  }
  v4_found.length = (uint16_t)total;
  return v4_found.length;
}

/* `n` bytes of the found file from `at` to the output at `to` */
static uint8_t v4_piece(uint32_t at, uint16_t to, uint16_t n)
{
  uint8_t b[V4_CHUNK];
  while (n) {
    uint16_t k = n;
    if (k > V4_CHUNK) k = V4_CHUNK;
    if (!V4_READ(v4_found.file, at, b, k)) return 0;
    V4_OUT(to, b, k);
    at += k;
    to = (uint16_t)(to + k);
    n = (uint16_t)(n - k);
  }
  return 1;
}

/* Copy what v4_find found. */
static uint8_t v4_copy(void)
{
  uint8_t h[6];
  uint32_t at, size;
  uint16_t to = 6;
  if (!v4_found.room) return v4_piece(v4_found.at, 0, v4_found.length);
  h[0] = (uint8_t)v4_found.length;
  h[1] = (uint8_t)(v4_found.length >> 8);
  h[2] = h[3] = 0;
  h[4] = 'R';
  h[5] = 'O';
  V4_OUT(0, h, 6);
  for (at = v4_found.at + 6; at < v4_found.end; at += size) {
    size = v4_header(v4_found.file, at, h, 0, 0);
    if (!size) return 0;
    if (!V4_KEPT(h)) continue;
    if (size > (uint16_t)(v4_found.length - to) || !v4_piece(at, to, (uint16_t)size)) return 0;
    to = (uint16_t)(to + size);
  }
  return (uint8_t)(to == v4_found.length);
}
