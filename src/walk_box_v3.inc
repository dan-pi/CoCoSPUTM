/* SCUMM v3 old-bundle walkboxes. Geometry and gate selection adapted
 * from ScummVM boxes.cpp / Actor_v3::findPathTowardsOld.
 * See COPYRIGHT.SCUMMVM. GPL-3.0-or-later.
 * Included by walk_box.c only for SCUMM_V3; v2 retains its original code. */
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

static int32_t v3_abs(int32_t n) { return n < 0 ? -n : n; }

static int16_t v3_word(const uint8_t *p)
{
  return (int16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint8_t v3_box(uint8_t id, v3_box_t *b)
{
  const uint8_t *p;
  uint8_t i;
  if (!num_walk_boxes || id == 255) return 0;
  if (id == num_walk_boxes) --id;       /* ScummVM's v3/v4 last+1 workaround */
  if (id >= num_walk_boxes) return 0;
  p = (const uint8_t *)walk_boxes + (uint16_t)id * 18;
  for (i = 0; i < 4; ++i) {
    b->p[i].x = v3_word(p + i * 4);
    b->p[i].y = v3_word(p + i * 4 + 2);
  }
  return 1;
}

static uint8_t v3_slope(const walk_point_v3_t *a, const walk_point_v3_t *b, const walk_point_v3_t *p)
{
  return ((int32_t)b->y - a->y) * ((int32_t)p->x - a->x) <=
         ((int32_t)p->y - a->y) * ((int32_t)b->x - a->x);
}

static uint8_t v3_contains(const v3_box_t *b, const walk_point_v3_t *p)
{
  uint8_t i;
  int16_t minx = b->p[0].x, maxx = minx, miny = b->p[0].y, maxy = miny;
  for (i = 1; i < 4; ++i) {
    minx = min(minx, b->p[i].x); maxx = max(maxx, b->p[i].x);
    miny = min(miny, b->p[i].y); maxy = max(maxy, b->p[i].y);
  }
  if (p->x < minx || p->x > maxx || p->y < miny || p->y > maxy) return 0;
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
  int32_t dx = (int32_t)e->x - s->x, dy = (int32_t)e->y - s->y;
  int32_t a, b, c, d;
  if (!dx) { r.x = s->x; r.y = p->y; }
  else if (!dy) { r.x = p->x; r.y = s->y; }
  else {
    d = dx * dx + dy * dy;
    if (v3_abs(dx) > v3_abs(dy)) {
      a = (int32_t)s->x * dy / dx;
      b = (int32_t)p->x * dx / dy;
      c = (a + b - s->y + p->y) * dy * dx / d;
      r.x = (int16_t)c;
      r.y = (int16_t)(c * dy / dx - a + s->y);
    }
    else {
      a = (int32_t)s->y * dx / dy;
      b = (int32_t)p->y * dy / dx;
      c = (a + b - s->x + p->x) * dy * dx / d;
      r.x = (int16_t)(c * dx / dy - a + s->x);
      r.y = (int16_t)c;
    }
  }
  if (v3_abs(dy) < v3_abs(dx)) {
    if (dx > 0) {
      if (r.x < s->x) r = *s; else if (r.x > e->x) r = *e;
    } else {
      if (r.x > s->x) r = *s; else if (r.x < e->x) r = *e;
    }
  } else {
    if (dy > 0) {
      if (r.y < s->y) r = *s; else if (r.y > e->y) r = *e;
    } else {
      if (r.y > s->y) r = *s; else if (r.y < e->y) r = *e;
    }
  }
  *out = r;
}

static uint32_t v3_distance(const walk_point_v3_t *a, const walk_point_v3_t *b)
{
  int32_t dx = (int32_t)a->x - b->x, dy = (int32_t)a->y - b->y;
  uint32_t ax = (uint32_t)v3_abs(dx), ay = (uint32_t)v3_abs(dy);
  if (ax > 4095 || ay > 4095) return 0xfffffful;
  return min(ax * ax + ay * ay, 0xfffffful);
}

static uint32_t v3_closest(const v3_box_t *b, const walk_point_v3_t *p, walk_point_v3_t *out)
{
  uint8_t i;
  uint32_t best = 0xfffffful;
  *out = *p;
  for (i = 0; i < 4; ++i) {
    walk_point_v3_t q;
    uint32_t d;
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
  uint32_t dist[8], best;
  uint16_t md[3];
  uint8_t closest[3], box[3], i, j, l1, l2;
  for (i = 0; i < 8; ++i) {
    if (i < 4) corner[i] = a->p[i]; else corner[i] = b->p[i - 4];
    dist[i] = v3_closest(i < 4 ? b : a, &corner[i], &near[i]);
  }
  for (j = 0; j < 3; ++j) {
    best = 65535ul;
    closest[j] = 255;
    for (i = 0; i < 8; ++i) if (dist[i] < best) { best = dist[i]; closest[j] = i; }
    if (closest[j] == 255) return 0;
    dist[closest[j]] = 65535ul;
    md[j] = v3_sqrt((uint16_t)best);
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

void walkbox_load_v3(uint16_t offset, uint16_t image_offset, uint16_t room_size)
{
  const uint8_t *base = (const uint8_t *)RES_MAPPED;
  uint16_t end;
  uint8_t i;
  num_walk_boxes = 0;
  walk_boxes = NULL; walk_box_matrix = NULL; v3_matrix_end = NULL;
  if (!offset || offset >= room_size || image_offset > room_size) return;
  end = offset + 1 + (uint16_t)base[offset] * 18;
  if (end < offset || end > image_offset) return;
  num_walk_boxes = base[offset];
  walk_boxes = (struct walk_box *)(base + offset + 1);
  for (i = 0; i < num_walk_boxes; ++i) walk_box_classes[i] = base[offset + 1 + (uint16_t)i * 18 + 17];
  walk_box_matrix = (uint8_t *)base + end;
  v3_matrix_end = base + image_offset;
}

uint8_t walkbox_get_next_box(uint8_t from, uint8_t to)
{
  SAVE_DS_AUTO_RESTORE
  const uint8_t *p;
  uint8_t row, result = 255;
  if (to == 255 || to >= num_walk_boxes) return 255;
  if (from == to || from == 255) return to;
  if (from >= num_walk_boxes || !walk_box_matrix) return 255;
  map_ds_resource(room_res_slot);
  p = walk_box_matrix;
  if (p < v3_matrix_end && *p == 255) ++p;
  for (row = 0; row < from; ++row) {
    while (p < v3_matrix_end && *p != 255) {
      if (v3_matrix_end - p < 3) return 255;
      p += 3;
    }
    if (p == v3_matrix_end) return 255;
    ++p;
  }
  while (p < v3_matrix_end && *p != 255) {
    if (v3_matrix_end - p < 3) return 255;
    if (p[0] <= to && to <= p[1]) result = p[2];
    p += 3;
  }
  return result < num_walk_boxes ? result : (uint8_t)255;
}

uint8_t walkbox_get_box_masking(uint8_t id)
{
  SAVE_DS_AUTO_RESTORE
  if (!num_walk_boxes || id == 255) return 0;
  if (id == num_walk_boxes) --id;
  if (id >= num_walk_boxes) return 0;
  map_ds_resource(room_res_slot);
  return ((const uint8_t *)walk_boxes)[(uint16_t)id * 18 + 16];
}

uint8_t walkbox_get_box_classes(uint8_t id)
{
  if (num_walk_boxes && id == num_walk_boxes) --id;
  return id < num_walk_boxes ? walk_box_classes[id] : (uint8_t)0;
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
  uint32_t best = 65535ul, d;
  int16_t i;
  uint8_t best_box = 255;
  if (a->ignore_boxes) return 255;
  p.x = *x; p.y = *y;
  best_point.x = a->last_box_x; best_point.y = a->last_box_y;
  map_ds_resource(room_res_slot);
  for (i = (int16_t)num_walk_boxes - 1; i >= 0; --i) {
    uint8_t flags = walk_box_classes[i];
    if ((flags & WALKBOX_CLASS_BOX_INVISIBLE) &&
        !((flags & WALKBOX_CLASS_BOX_PLAYER_ONLY) && !vm_is_player(actor_id))) continue;
    if (!v3_box((uint8_t)i, &b)) continue;
    if (v3_contains(&b, &p)) { best_point = p; best_box = (uint8_t)i; break; }
    d = v3_closest(&b, &p, &q);
    if (d < best) { best = d; best_point = q; best_box = (uint8_t)i; }
  }
  *x = a->last_box_x = best_point.x;
  *y = a->last_box_y = best_point.y;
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

uint16_t walkbox_get_corrected_box_position(struct walk_box *box, uint8_t *x, uint8_t *y)
{
  SAVE_DS_AUTO_RESTORE
  v3_box_t b;
  walk_point_v3_t p, q;
  uint32_t d;
  uint8_t id = (uint8_t)(((const uint8_t *)box - (const uint8_t *)walk_boxes) / 18);
  p.x = (int16_t)*x << 3; p.y = (int16_t)*y << 1;
  map_ds_resource(room_res_slot);
  if (!v3_box(id, &b)) return 65535;
  if (v3_contains(&b, &p)) return 0;
  d = v3_closest(&b, &p, &q);
  *x = (uint8_t)(q.x >> 3); *y = (uint8_t)(q.y >> 1);
  return d < 65535ul ? (uint16_t)d : (uint16_t)65535;
}

void walkbox_find_closest_box_point(uint8_t id, uint8_t *x, uint8_t *y)
{
  SAVE_DS_AUTO_RESTORE
  v3_box_t b;
  walk_point_v3_t p, q;
  p.x = (int16_t)*x << 3; p.y = (int16_t)*y << 1;
  map_ds_resource(room_res_slot);
  if (!v3_box(id, &b) || v3_contains(&b, &p)) return;
  v3_closest(&b, &p, &q);
  *x = (uint8_t)(q.x >> 3); *y = (uint8_t)(q.y >> 1);
}


void walkbox_set_classes_v3(uint8_t box, uint8_t flags)
{
  if (box < num_walk_boxes) walk_box_classes[box] = flags;
}
