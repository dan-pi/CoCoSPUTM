/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* SCUMM v3 old-bundle walkboxes. Geometry and gate selection adapted
 * from ScummVM boxes.cpp / Actor_v3::findPathTowardsOld.
 * See COPYRIGHT.SCUMMVM. GPL-3.0-or-later.
 * Included by walk_box.c only for SCUMM_V3. */
#include "actor.h"
#include "resource.h"
#include "memory.h"
#include <string.h>

uint8_t num_walk_boxes;
struct walk_box *walk_boxes;
uint8_t *walk_box_matrix;
extern uint8_t walk_box_classes[256];
static const uint8_t *v3_matrix_end;

typedef struct { walk_point_v3_t p[4]; } v3_box_t;
#include "walk_near_v3.h"
#ifdef SCUMM_V4
#include "script.h"                     /* v4_room_block, V4_BLOCK */
#define BOX_BYTES 20                    /* v4: and a scale word */
#else
#define BOX_BYTES 18
#endif

static void forget_near(void)
{
  uint8_t i = WALK_NEAR;
  do walk_near[--i].actor = 0xFF; while (i);
}

#ifdef _CMOC_VERSION_
/* walk_math.asm: CMOC's 32-bit multiply and divide are far too slow here */
void wb_mul(int32_t *out, int16_t a, int16_t b);
void wb_mul32(int32_t *n, int16_t m);
void wb_div(int32_t *n, const int32_t *d);
uint8_t wb_slope(const walk_point_v3_t *a, const walk_point_v3_t *b,
                 const walk_point_v3_t *p);
#else
static void wb_mul(int32_t *out, int16_t a, int16_t b) { *out = (int32_t)a * b; }
static void wb_mul32(int32_t *n, int16_t m) { *n = (int32_t)((uint32_t)*n * (uint32_t)(int32_t)m); }
static void wb_div(int32_t *n, const int32_t *d) { *n /= *d; }
static uint8_t wb_slope(const walk_point_v3_t *a, const walk_point_v3_t *b,
                        const walk_point_v3_t *p)
{
  return ((int32_t)b->y - a->y) * ((int32_t)p->x - a->x) <=
         ((int32_t)p->y - a->y) * ((int32_t)b->x - a->x);
}
#endif

static int16_t v3_word(const uint8_t *p)
{
  return (int16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint8_t v3_box(uint8_t id, v3_box_t *b)
{
  const uint8_t *p;
  int16_t *to;
  uint8_t i;
  if (!num_walk_boxes || id == 255) return 0;
  if (id == num_walk_boxes) --id;       /* ScummVM's v3/v4 last+1 workaround */
  if (id >= num_walk_boxes) return 0;
  p = (const uint8_t *)walk_boxes + (uint16_t)id * BOX_BYTES;
  to = &b->p[0].x;
  i = 8;
  do {
    *to++ = v3_word(p);
    p += 2;
  } while (--i);
  return 1;
}

#define v3_slope(a, b, p) wb_slope(a, b, p)

static uint16_t v3_gap;                 /* v3_contains: how far the point is from what is round the box */

static uint8_t v3_contains(const v3_box_t *b, const walk_point_v3_t *p)
{
  uint8_t i;
  const int16_t *q = &b->p[0].x, *at = &p->x;
  v3_gap = 0;
  for (i = 0; i < 2; ++i, ++q, ++at) {   /* across, then down */
    int16_t low = q[0], high = low, v = *at;
    low = min(low, q[2]); high = max(high, q[2]);
    low = min(low, q[4]); high = max(high, q[4]);
    low = min(low, q[6]); high = max(high, q[6]);
    if (v < low) v = low - v;
    else if (v > high) v -= high;
    else continue;
    if ((uint16_t)v > v3_gap) v3_gap = (uint16_t)v;
  }
  if (v3_gap) return 0;
  for (i = 0; i < 4; ++i) {
    if (!v3_slope(&b->p[i], &b->p[(i + 1) & 3], p)) return 0;
  }
  return 1;
}

/* Preserve ScummVM's integer division order, including its slope rounding,
 * rather than substituting a floating-point orthogonal projection. */
static void v3_line(const walk_point_v3_t *s, const walk_point_v3_t *e, const walk_point_v3_t *p, walk_point_v3_t *out)
{
  walk_point_v3_t r;
  int16_t from, to, at;
  int16_t dx = (int16_t)(e->x - s->x), dy = (int16_t)(e->y - s->y);
  uint16_t ax = (uint16_t)(dx < 0 ? -dx : dx), ay = (uint16_t)(dy < 0 ? -dy : dy);
  int32_t a, b, c, d, t, wx, wy;
  if (!dx) { r.x = s->x; r.y = p->y; }
  else if (!dy) { r.x = p->x; r.y = s->y; }
  else {
    wb_mul(&d, dx, dx);
    wb_mul(&t, dy, dy);
    d += t;
    wx = dx;
    wy = dy;
    if (ax > ay) {
      wb_mul(&a, s->x, dy);
      wb_div(&a, &wx);
      wb_mul(&b, p->x, dx);
      wb_div(&b, &wy);
      c = a + b - s->y + p->y;
      wb_mul32(&c, dy);
      wb_mul32(&c, dx);
      wb_div(&c, &d);
      r.x = (int16_t)c;
      t = c;
      wb_mul32(&t, dy);
      wb_div(&t, &wx);
      r.y = (int16_t)((int16_t)t - (int16_t)a + s->y);
    }
    else {
      wb_mul(&a, s->y, dx);
      wb_div(&a, &wy);
      wb_mul(&b, p->y, dy);
      wb_div(&b, &wx);
      c = a + b - s->x + p->x;
      wb_mul32(&c, dy);
      wb_mul32(&c, dx);
      wb_div(&c, &d);
      t = c;
      wb_mul32(&t, dx);
      wb_div(&t, &wy);
      r.x = (int16_t)((int16_t)t - (int16_t)a + s->x);
      r.y = (int16_t)c;
    }
  }
  /* no farther than the ends, going by the longer side */
  if (ay < ax) { from = s->x; to = e->x; at = r.x; ay = dx > 0; }
  else { from = s->y; to = e->y; at = r.y; ay = dy > 0; }
  if (ay ? at < from : at > from) *out = *s;
  else if (ay ? at > to : at < to) *out = *e;
  else *out = r;
}

/* Squared, and 65535 for all that is as far or farther: nobody keeps those
 * (ScummVM's callers start from 0xFFFF). */
static uint16_t v3_square(uint16_t n)
{
  return n > 255 ? 65535u : n * n;       /* (CMOC keeps 8 bits of a byte times a byte) */
}

static uint16_t v3_distance(const walk_point_v3_t *a, const walk_point_v3_t *b)
{
  uint16_t x = v3_square((uint16_t)(a->x > b->x ? a->x - b->x : b->x - a->x));
  uint16_t y = v3_square((uint16_t)(a->y > b->y ? a->y - b->y : b->y - a->y));
  x += y;
  return x < y ? 65535u : x;
}

static uint16_t v3_closest(const v3_box_t *b, const walk_point_v3_t *p, walk_point_v3_t *out)
{
  uint8_t i;
  uint16_t best = 65535u;
  *out = *p;
  for (i = 0; i < 4; ++i) {
    walk_point_v3_t q;
    uint16_t d;
    v3_line(&b->p[i], &b->p[(i + 1) & 3], p, &q);
    d = v3_distance(p, &q);
    if (d < best) { best = d; *out = q; }
  }
  return best;
}

static uint16_t v3_sqrt(uint16_t n)
{
  uint16_t r = 0, bit = 0x4000;
  while (bit > n) bit >>= 2;
  while (bit) {
    if (n >= r + bit) { n -= r + bit; r = (r >> 1) + bit; }
    else r >>= 1;
    bit >>= 2;
  }
  return r;
}

static uint8_t v3_gates(const v3_box_t *a, const v3_box_t *b,
    walk_point_v3_t ga[2], walk_point_v3_t gb[2])
{
  walk_point_v3_t corner[8], near[8];
  uint16_t dist[8], best;
  uint16_t md[3];
  uint8_t closest[3], box[3], i, j, l1, l2;
  for (i = 0; i < 8; ++i) {
    if (i < 4) corner[i] = a->p[i]; else corner[i] = b->p[i - 4];
    dist[i] = v3_closest(i < 4 ? b : a, &corner[i], &near[i]);
  }
  for (j = 0; j < 3; ++j) {
    best = 65535u;
    closest[j] = 255;
    for (i = 0; i < 8; ++i) if (dist[i] < best) { best = dist[i]; closest[j] = i; }
    if (closest[j] == 255) return 0;
    dist[closest[j]] = 65535u;
    md[j] = v3_sqrt(best);
    box[j] = closest[j] > 3;
  }
  if (box[0] == box[1] && abs((int16_t)(md[0] - md[1])) < 4) { l1 = 0; l2 = 1; }
  else if (box[0] == box[1] && md[0] == md[1]) { l1 = 0; l2 = 1; }
  else if (box[0] == box[2] && md[0] == md[2]) { l1 = 0; l2 = 2; }
  else if (box[1] == box[2] && md[1] == md[2]) { l1 = 1; l2 = 2; }
  else if (box[0] == box[2] && abs((int16_t)(md[0] - md[2])) < 4) { l1 = 0; l2 = 2; }
  else if (abs((int16_t)(md[0] - md[2])) < 4) { l1 = 1; l2 = 2; }
  else if (abs((int16_t)(md[0] - md[1])) < 4) { l1 = 0; l2 = 1; }
  else { l1 = l2 = 0; }
  i = closest[l1]; j = closest[l2];
  if (i < 4) { ga[0] = corner[i]; ga[1] = near[i]; }
  else { ga[0] = near[i]; ga[1] = corner[i]; }
  if (j < 4) { gb[0] = corner[j]; gb[1] = near[j]; }
  else { gb[0] = near[j]; gb[1] = corner[j]; }
  return 1;
}

#ifdef SCUMM_V4
#include "v4_room.h"
/* A box's scale is the word at the end of its record in the room: read
 * there, and changed there by scripts (script.c), as ScummVM does.  The
 * slots are fixed data, which the scripts write too. */
v4_scale_slot walk_scale_slots[V4_SCALE_SLOTS];

static uint8_t v4_byte(const uint8_t *p) { return p[1] ? (uint8_t)255 : p[0]; }

/* the room's "BX" block (count, boxes, matrix) and "SA" scale slots */
static uint16_t v4_block_end(uint16_t o)
{
  const uint8_t *p = (const uint8_t *)RES_MAPPED + o;
  return (uint16_t)(o + (p[0] | ((uint16_t)p[1] << 8)));
}

static void load_scales_v4(void)
{
  uint16_t o = v4_room_block('S', 'A', -1), len = 0;
  const uint8_t *sa;
  uint8_t i;
  if (o) len = (uint16_t)(v4_block_end(o) - o - V4_BLOCK);
  sa = (const uint8_t *)RES_MAPPED + o + V4_BLOCK;
  for (i = 0; i < V4_SCALE_SLOTS; ++i) {
    v4_scale_slot *s = &walk_scale_slots[i];
    s->s1 = s->y1 = s->s2 = s->y2 = 0;
    if ((uint16_t)((uint16_t)(i + 1) * 8) > len) continue;
    s->s1 = v4_byte(sa);
    s->y1 = v4_byte(sa + 2);
    s->s2 = v4_byte(sa + 4);
    s->y2 = v4_byte(sa + 6);
    sa += 8;
  }
}

uint8_t walkbox_scale_v4(uint8_t box, int16_t y)
{
  SAVE_DS_AUTO_RESTORE
  if (box >= num_walk_boxes) return 255;
  map_ds_resource(room_res_slot);
  return v4_word_scale((uint16_t)v3_word((const uint8_t *)walk_boxes +
      (uint16_t)box * BOX_BYTES + 18), walk_scale_slots, y);
}
#endif

void walkbox_load_v3(uint16_t offset, uint16_t image_offset, uint16_t room_size)
{
  const uint8_t *base = (const uint8_t *)RES_MAPPED;
  uint16_t end;
  uint8_t i;
  num_walk_boxes = 0;
  forget_near();
  walk_boxes = NULL; walk_box_matrix = NULL; v3_matrix_end = NULL;
#ifdef SCUMM_V4
  load_scales_v4();
  offset = v4_room_block('B', 'X', -1);
  if (!offset) return;
  image_offset = v4_block_end(offset);
  offset += V4_BLOCK;
#endif
  if (!offset || offset >= room_size || image_offset > room_size) return;
  end = offset + 1 + (uint16_t)base[offset] * BOX_BYTES;
  if (end < offset || end > image_offset) return;
  num_walk_boxes = base[offset];
  walk_boxes = (struct walk_box *)(base + offset + 1);
  for (i = 0; i < num_walk_boxes; ++i) walk_box_classes[i] = base[offset + 1 + (uint16_t)i * BOX_BYTES + 17];
  walk_box_matrix = (uint8_t *)base + end;
  v3_matrix_end = base + image_offset;
}

uint8_t walkbox_contains_pixels(uint8_t id, int16_t x, int16_t y)
{
  SAVE_DS_AUTO_RESTORE
  v3_box_t b;
  walk_point_v3_t p;
  p.x = x; p.y = y;
  map_ds_resource(room_res_slot);
  return v3_box(id, &b) && v3_contains(&b, &p);
}

uint8_t walkbox_correct_pixels(uint8_t actor_id, int16_t *x, int16_t *y)
{
  SAVE_DS_AUTO_RESTORE
  actor_v3_t *a = &actors.v3[actor_id];
  walk_point_v3_t p, q, best_point;
  v3_box_t b;
  uint16_t best = 65535u, d;
  int16_t i;
  uint8_t best_box = 255;
  walk_near_t *c;
  uint8_t who;
  if (a->ignore_boxes) return 255;
  who = vm_is_player(actor_id) ? (uint8_t)(actor_id | 0x80) : actor_id;   /* (some boxes are not for players) */
  p.x = *x; p.y = *y;
  for (c = walk_near; c < walk_near + WALK_NEAR; ++c) {
    if (c->actor == who && c->from.x == p.x && c->from.y == p.y) {
      *x = a->last_box_x = c->to.x;
      *y = a->last_box_y = c->to.y;
      return c->box;
    }
  }
  best_point.x = a->last_box_x; best_point.y = a->last_box_y;
  map_ds_resource(room_res_slot);
  WALKBOX_FOR_EACH_ELIGIBLE(actor_id, i) {
    if (!v3_box((uint8_t)i, &b)) continue;
    if (v3_contains(&b, &p)) { best_point = p; best_box = (uint8_t)i; break; }
    /* No nearer than what is round it, less what the division rounds away: on
     * Monkey Island's ghost ship a third of the time went on this. */
    if (v3_gap > 3 && v3_square(v3_gap - 3) >= best) continue;
    d = v3_closest(&b, &p, &q);
    WALKBOX_KEEP_CLOSER(d, best, i, best_box, q.x, q.y, best_point.x, best_point.y);
  }
  *x = a->last_box_x = best_point.x;
  *y = a->last_box_y = best_point.y;
  if (best_box != 255) {                 /* (else it is where he was, not a rule) */
    c = &walk_near[walk_near_next = (uint8_t)(walk_near_next + 1) & (WALK_NEAR - 1)];
    c->actor = who;
    c->from = p;
    c->to = best_point;
    c->box = best_box;
  }
  return best_box;
}

uint8_t walkbox_gate_pixels(uint8_t from, uint8_t next, uint8_t final,
    int16_t x, int16_t y, int16_t dest_x, int16_t dest_y,
    walk_point_v3_t *p2, walk_point_v3_t *p3)
{
  SAVE_DS_AUTO_RESTORE
  v3_box_t a, b;
  walk_point_v3_t ga[2], gb[2], pos, dest;
  p2->x = p3->x = 32000; p2->y = p3->y = 0;
  pos.x = x; pos.y = y; dest.x = dest_x; dest.y = dest_y;
  map_ds_resource(room_res_slot);
  if (!v3_box(from, &a) || !v3_box(next, &b) || !v3_gates(&a, &b, ga, gb)) return 0;
  if (next == final && v3_slope(&pos, &dest, &ga[0]) != v3_slope(&pos, &dest, &gb[0]) &&
      v3_slope(&pos, &dest, &ga[1]) != v3_slope(&pos, &dest, &gb[1])) return 1;
  v3_line(&ga[1], &gb[1], &pos, p3);
  if (v3_slope(&pos, p3, &ga[0]) == v3_slope(&pos, p3, &gb[0])) v3_line(&ga[0], &gb[0], &pos, p2);
  return 1;
}

/* Compatibility entry points for callers which still express coordinates
 * in v2 display units. The v3 actor walker uses the pixel APIs above. */
uint8_t walkbox_correct_position_to_closest_box(uint8_t id, uint8_t *x, uint8_t *y)
{
  int16_t px = (int16_t)*x << 3, py = (int16_t)*y << 1;
  uint8_t box = walkbox_correct_pixels(id, &px, &py);
  *x = (uint8_t)(px >> 3); *y = (uint8_t)(py >> 1);
  return box;
}

void walkbox_set_classes_v3(uint8_t box, uint8_t flags)
{
  if (box < num_walk_boxes) walk_box_classes[box] = flags;
  forget_near();
}
