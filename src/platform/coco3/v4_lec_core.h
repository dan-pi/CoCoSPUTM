/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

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
 *   V4_COPY(file, at, to, n)    (optional) the two at once
 *
 * Scripts, sounds and costumes are copied as they are.  A room is given the
 * layout the engine reads for v3 (Loom, Indy 3), whose picture and object
 * formats are the same:
 *   29 bytes   header (words high byte first): size 0, width 4, height 6,
 *              picture 10 (the "BM" block's data), object count 20
 *   2n bytes   each object's image offset (high byte first)
 *   2n bytes   each object's code offset (low byte first)
 *   the room's blocks, without "OI" and "OC"
 *   the "OI"s that fit in V4_ROOM_BUDGET, those with the same picture once
 *   (the catacombs' walls are there twice; an object without one has its image
 *   offset at the first code: no image)
 *   the "OC"s: from their third byte they are v3 object code, so their size,
 *   name offset and verb offsets are made relative to there
 */
#pragma once

#include <stdint.h>

#define V4_ROOMS 100
#define V4_IDS 200                  /* scripts, sounds, costumes */
#define V4_OBJECTS 1000
/* disks, then room, u24; then where each room is in one .LEC (its "FO") */
#define V4_FO (V4_ROOMS + 3 * V4_IDS * 4)
#define V4_TABLES (V4_FO + V4_ROOMS * 4)
#define V4_SCRIPT 0
#define V4_SOUND 1
#define V4_COSTUME 2
#define V4_ROOM 3
#define V4_MAX_LENGTH 0xff00u
#define V4_CHUNK 64
#define V4_ROOM_HEADER 29
#ifndef V4_MAX_ROOM_OBJECTS
#define V4_MAX_ROOM_OBJECTS 64      /* (MAX_OBJECTS; the most is 63) */
#endif
#ifndef V4_ROOM_BUDGET
#ifdef GAME_PASS
#define V4_ROOM_BUDGET 0xb000u      /* object images stop here (heap: 64K) */
#else
#define V4_ROOM_BUDGET 0xc500u      /* all of Monkey Island's but the SCUMM Bar's */
#endif
#endif

/* (a large image leaves this for the small ones after it: the bar's mugs) */
#define V4_SMALL_IMAGE 256
#define V4_SMALL_ROOM  0x240

/* the resource v4_find found */
static struct {
  uint8_t file, room;               /* (room: copy it without pictures) */
  uint32_t at, end;                 /* its block in the file */
  uint16_t length;                  /* as copied */
} v4_found;

static uint8_t v4_fo_file;          /* whose "FO" is in the tables (0: none) */

#ifdef _CMOC_VERSION_                /* (shifts of 32 bits are slow and long there) */
static uint32_t v4_long(const uint8_t *p)
{
  uint32_t v;
  uint8_t *q = (uint8_t *)&v;
  q[0] = p[3];
  q[1] = p[2];
  q[2] = p[1];
  q[3] = p[0];
  return v;
}
#else
static uint32_t v4_long(const uint8_t *p)
{
  return (uint32_t)(p[0] | ((uint16_t)p[1] << 8)) |
         ((uint32_t)(p[2] | ((uint16_t)p[3] << 8)) << 16);
}
#endif

static uint8_t v4_index_load(void)
{
  uint8_t b[V4_CHUNK], seen = 0, i;
  uint32_t at = 0;
  v4_fo_file = 0;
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

/* The offset of `room`'s "RO" in its disk's file (0: none); *disk is set.
 * The file's "FO" is kept: it is at its start, and reading it for every
 * resource asks for that disk again when the file runs over several (the
 * Passport sampler). */
static uint32_t v4_room_start(uint8_t room, uint8_t *disk)
{
  uint8_t buf[V4_CHUNK], count, i, k, n;
  uint32_t at;
  if (room >= V4_ROOMS) return 0;
  V4_TAB_GET(room, disk, 1);
  if (!*disk) return 0;
  if (*disk != v4_fo_file) {
    v4_fo_file = 0;
    if (!V4_READ(*disk, 12, &count, 1)) return 0;
    for (i = 0; i < 4; ++i) buf[i] = 0;
    for (i = 0; i < V4_ROOMS; ++i) V4_TAB_PUT((uint16_t)(V4_FO + (uint16_t)i * 4), buf, 4);
    for (i = 0; i < count; i = (uint8_t)(i + n)) {
      const uint8_t *e = buf;
      n = (uint8_t)(count - i);
      if (n > V4_CHUNK / 5) n = V4_CHUNK / 5;
      if (!V4_READ(*disk, 13 + (uint32_t)i * 5, buf, (uint16_t)(n * 5))) return 0;
      for (k = 0; k < n; ++k, e += 5) {
        if (e[0] < V4_ROOMS) V4_TAB_PUT((uint16_t)(V4_FO + (uint16_t)e[0] * 4), (uint8_t *)e + 1, 4);
      }
    }
    v4_fo_file = *disk;
  }
  V4_TAB_GET((uint16_t)(V4_FO + (uint16_t)room * 4), buf, 4);
  at = v4_long(buf);
  if (!at) return 0;
  return at + 8;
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

/* the room v4_find laid out */
static struct {
  uint16_t width, height, fixed_total;   /* all but the images */
  uint8_t objects;
  uint32_t picture;                 /* "BM" (0: none) */
  uint16_t id[V4_MAX_ROOM_OBJECTS], image[V4_MAX_ROOM_OBJECTS];
  uint16_t like[V4_MAX_ROOM_OBJECTS];    /* what tells the images apart */
} v4_room;
static uint16_t v4_left;                 /* for more images */

static void v4_budget(void)
{
  v4_left = 0;
  if (v4_room.fixed_total < V4_ROOM_BUDGET) v4_left = V4_ROOM_BUDGET - v4_room.fixed_total;
}

/* What to do with an "OI" of `size` at `at`, the `count`th that is kept: 0 it
 * doesn't fit, else 1 more than the first with the same picture (itself, or a
 * large one before it). They are told apart by their size and 32 bytes from
 * their middle; check_limits.py makes sure that this is enough. */
static uint8_t v4_image(uint32_t at, uint16_t size, uint8_t count)
{
  uint8_t b[32], k;
  uint16_t like = size, need = size;
  if (size >= V4_SMALL_IMAGE) {
    if (!V4_READ(v4_found.file, at + (size >> 1), b, 32)) return 0;
    for (k = 0; k < 32; ++k) {
      like += like << 2;
      like += b[k];
    }
    need += V4_SMALL_ROOM;
  }
  v4_room.like[count] = like;              /* (a small one's is its size: under 256) */
  if (like >= V4_SMALL_IMAGE) {
    for (k = 0; v4_room.like[k] != like; ++k) { }
    if (k < count) return (uint8_t)(k + 1);
  }
  if (need > v4_left) return 0;
  v4_left -= size;
  return (uint8_t)(count + 1);
}

#define V4_IS(h, a, b) ((h)[4] == (a) && (h)[5] == (b))

/* The room at `ro`: its size as v4_copy will write it, 0 if it is no room. */
static uint16_t v4_room_find(uint32_t ro)
{
  uint8_t h[12], objects = 0, count = 0;
  uint32_t at, size, other = 0, code = 0;
  size = v4_header(v4_found.file, ro, h, 'R', 'O');
  if (!size) return 0;
  v4_found.at = ro;
  v4_found.end = ro + size;
  for (at = ro + 6; at < v4_found.end; at += size) {
    size = v4_header(v4_found.file, at, h, 0, 0);
    if (!size || size > v4_found.end - at || size > V4_MAX_LENGTH) return 0;
    if (V4_IS(h, 'H', 'D')) {
      if (size < 12 || !V4_READ(v4_found.file, at + 6, h, 6)) return 0;
      v4_room.width = (uint16_t)(h[0] | ((uint16_t)h[1] << 8));
      v4_room.height = (uint16_t)(h[2] | ((uint16_t)h[3] << 8));
      other += size;
    } else if (V4_IS(h, 'O', 'C')) {
      if (size < 20) return 0;
      if (count < V4_MAX_ROOM_OBJECTS) { code += size; ++count; }
    } else if (!V4_IS(h, 'O', 'I')) {
      other += size;
    }
    if (other + code > V4_MAX_LENGTH) return 0;
  }
  objects = count;
  other += V4_ROOM_HEADER + (uint16_t)(objects * 4);
  if (other + code > V4_MAX_LENGTH) return 0;
  v4_room.fixed_total = (uint16_t)(other + code);
  v4_budget();
  /* object images, in order, while they fit */
  count = 0;
  for (at = ro + 6; at < v4_found.end; at += size) {
    size = v4_header(v4_found.file, at, h, 0, 0);
    if (!size) return 0;
    if (V4_IS(h, 'O', 'I') && size > 10 && count < V4_MAX_ROOM_OBJECTS &&
        v4_image(at, (uint16_t)size, count)) ++count;
  }
  v4_room.objects = objects;
  code = v4_left;
  v4_budget();
  return (uint16_t)(v4_room.fixed_total + (v4_left - (uint16_t)code));
}

/* Find a resource: its length as v4_copy will write it, 0 if there is none
 * or it is too long. */
static uint16_t v4_find(uint8_t kind, uint8_t id)
{
  uint8_t h[6], e[5], room = id;
  uint32_t ro, at, size;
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
    e[4] = 0;
    at = ro + v4_long(e + 1);
    size = v4_header(v4_found.file, at, h, kind == V4_COSTUME ? 'C' : 'S',
                     kind == V4_SCRIPT ? 'C' : 'O');
    /* (the upgrade's Roland tracks are tagged RO) */
    if (!size || size > V4_MAX_LENGTH) return 0;
    v4_found.at = at;
    v4_found.length = (uint16_t)size;
    return v4_found.length;
  }
  v4_found.length = v4_room_find(ro);
  return v4_found.length;
}

/* The "WA" (PC speaker and PCjr) or "AD" (AdLib) track of sound `id` (`tag`:
 * its first letter), which may sit inside a nested "SO": the length to copy,
 * 0 if there is none or it is over `limit`.
 * The block is copied whole: the script offsets count from its start, past
 * a 6-byte header (the player's HDR; Loom and Indy 3's sounds have 4). */
static uint16_t v4_find_track(uint8_t id, char tag, uint16_t limit)
{
  uint8_t h[6];
  uint32_t at, end, size;
  if (!v4_find(V4_SOUND, id)) return 0;
  at = v4_found.at + 6;
  end = v4_found.at + v4_found.length;
  while (at + 6 <= end) {
    size = v4_header(v4_found.file, at, h, 0, 0);
    if (!size || size > end - at) return 0;
    if (h[4] == (uint8_t)tag) {
      if (size < 10 || size > limit) return 0;
      v4_found.at = at;                /* whole: its offsets are from here */
      v4_found.length = (uint16_t)size;
      return v4_found.length;
    }
    if (h[4] == 'S' && h[5] == 'O') size = 6;   /* (into it) */
    at += size;
  }
  return 0;
}

/* `n` bytes of the found file from `at` to the output at `to` */
static uint8_t v4_piece(uint32_t at, uint16_t to, uint16_t n)
{
#ifdef V4_COPY
  return V4_COPY(v4_found.file, at, to, n);
#else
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
#endif
}

static void v4_out_be(uint16_t at, uint16_t v)
{
  uint8_t b[2];
  b[0] = (uint8_t)(v >> 8);
  b[1] = (uint8_t)v;
  V4_OUT(at, b, 2);
}

static void v4_out_le(uint16_t at, uint16_t v)
{
  uint8_t b[2];
  b[0] = (uint8_t)v;
  b[1] = (uint8_t)(v >> 8);
  V4_OUT(at, b, 2);
}

/* The object code copied to `to` from `at`: make it v3's, which starts two
 * bytes in. */
static uint8_t v4_object(uint32_t at, uint16_t to, uint16_t size)
{
  uint8_t b[3];
  uint16_t p;
  v4_out_le((uint16_t)(to + 2), (uint16_t)(size - 2));
  if (!V4_READ(v4_found.file, at + 18, b, 1)) return 0;
  b[0] = (uint8_t)(b[0] - 2);                    /* the name */
  V4_OUT((uint16_t)(to + 18), b, 1);
  for (p = 19; p < size; p = (uint16_t)(p + 3)) {
    if (!V4_READ(v4_found.file, at + p, b, 1)) return 0;
    if (!b[0]) return 1;
    if ((uint16_t)(size - p) < 3 || !V4_READ(v4_found.file, at + p, b, 3)) return 0;
    v4_out_le((uint16_t)(to + p + 1), (uint16_t)((b[1] | ((uint16_t)b[2] << 8)) - 2));
  }
  return 0;                                      /* no end to the verbs */
}

static uint8_t v4_room_copy(void)
{
  uint8_t h[V4_ROOM_HEADER], b[2], i, n = v4_room.objects, count = 0;
  uint32_t at, size;
  uint16_t to = (uint16_t)(V4_ROOM_HEADER + (uint16_t)(n * 4)), picture = 0;
  uint16_t first_code;

  /* the blocks that are neither images nor code */
  for (at = v4_found.at + 6; at < v4_found.end; at += size) {
    size = v4_header(v4_found.file, at, h, 0, 0);
    if (!size) return 0;
    if (V4_IS(h, 'O', 'I') || V4_IS(h, 'O', 'C')) continue;
    if (V4_IS(h, 'B', 'M')) picture = (uint16_t)(to + 6);
    if (!v4_piece(at, to, (uint16_t)size)) return 0;
    to = (uint16_t)(to + size);
  }

  /* the images that fit, noting each one's object */
  v4_budget();
  for (i = 0; i < n; ++i) v4_room.id[i] = v4_room.image[i] = 0;
  for (at = v4_found.at + 6; at < v4_found.end; at += size) {
    size = v4_header(v4_found.file, at, h, 0, 0);
    if (!size) return 0;
    if (!V4_IS(h, 'O', 'I') || size <= 10 || count >= V4_MAX_ROOM_OBJECTS) continue;
    i = v4_image(at, (uint16_t)size, count);
    if (!i) continue;
    v4_room.image[count] = v4_room.image[(uint8_t)(i - 1)];
    if (i > count) {
      if (!v4_piece(at, to, (uint16_t)size)) return 0;
      v4_room.image[count] = (uint16_t)(to + 8);
      to = (uint16_t)(to + size);
    }
    if (!V4_READ(v4_found.file, at + 6, b, 2)) return 0;
    v4_room.id[count] = (uint16_t)(b[0] | ((uint16_t)b[1] << 8));
    ++count;
  }

  /* the code, and the two tables */
  first_code = (uint16_t)(to + 2);
  i = 0;
  for (at = v4_found.at + 6; at < v4_found.end && i < n; at += size) {
    uint16_t id, image, k;
    size = v4_header(v4_found.file, at, h, 0, 0);
    if (!size) return 0;
    if (!V4_IS(h, 'O', 'C')) continue;
    if (!v4_piece(at, to, (uint16_t)size) || !V4_READ(v4_found.file, at + 6, b, 2) ||
        !v4_object(at, to, (uint16_t)size)) return 0;
    id = (uint16_t)(b[0] | ((uint16_t)b[1] << 8));
    image = first_code;
    for (k = 0; k < count; ++k) {
      if (v4_room.id[k] == id) { image = v4_room.image[k]; break; }
    }
    v4_out_be((uint16_t)(V4_ROOM_HEADER + i * 2), image);
    v4_out_le((uint16_t)(V4_ROOM_HEADER + n * 2 + i * 2), (uint16_t)(to + 2));
    to = (uint16_t)(to + size);
    ++i;
  }

  for (i = 0; i < V4_ROOM_HEADER; ++i) h[i] = 0;
  h[20] = n;
  V4_OUT(0, h, V4_ROOM_HEADER);
  v4_out_be(0, v4_found.length);
  v4_out_be(4, v4_room.width);
  v4_out_be(6, v4_room.height);
  v4_out_be(10, picture);
  return (uint8_t)(to == v4_found.length);
}

/* Copy what v4_find found. */
static uint8_t v4_copy(void)
{
  if (!v4_found.room) return v4_piece(v4_found.at, 0, v4_found.length);
  return v4_room_copy();
}
