/* Picture verbs on the screen (see v3_picverbs.h). */
#include "memmap.h"
#include "v3_picverbs.h"
#include "v3_native_strip.h"
#include "map.h"
#include "v3_picverbs_data.h"

/* Put verb `v`'s picture (or black, if clear) on screen b. */
static void pv_blit(const struct picverb *v, uint8_t b, uint8_t clear)
{
  const uint8_t *image = (const uint8_t *)(0xA000u + (v->data & 0x1FFF));
  const uint8_t *src;
  uint8_t screen = b ? BLK_SCREEN_B : BLK_SCREEN_A;
#if SPLIT_SCROLL
  gfx_picture_screen(b, 1);             /* (marks the panel; text rows: no offset) */
#else
  uint8_t xoff = gfx_picture_screen(b, 1);
#endif
  uint8_t s, r, col, row;
  uint16_t at, len, size, *out;

  MAP_MMU(SLOT_DATA1) = (v->data & PV_IN_B) ? BLK_PV_B : BLK_PV_A;
  size = (uint16_t)(image[0] | ((uint16_t)image[1] << 8));
  for (s = 0; s < v->w; ++s) {
    col = (uint8_t)(v->x * 4 + s * 4);
    if (col >= SCREEN_WIDTH / 2) break;
    if (!clear) {
      at = (uint16_t)(image[2 + 2 * s] | ((uint16_t)image[3 + 2 * s] << 8));
      len = (uint16_t)((s + 1 < v->w
             ? (uint16_t)(image[4 + 2 * s] | ((uint16_t)image[5 + 2 * s] << 8))
             : size) - at);
      v3_native_image(image + at, len, v->h, PV->scratch);
    }
    src = PV->scratch;
    for (r = 0, row = (uint8_t)(v->y * 8 + SCREEN_YOFF);
         r < v->h && row < SCREEN_HEIGHT + SCREEN_YOFF - (SCREEN_YOFF != 0); ++r, ++row) {
      MAP_MMU(SLOT_DATA0) = (uint8_t)(screen + (row >> 5));
#if SPLIT_SCROLL
      out = (uint16_t *)(0x8000u + ((uint16_t)(row & 31) << 8) + col);   /* (below the picture) */
#else
      out = (uint16_t *)(0x8000u + ((uint16_t)(row & 31) << 8) + xoff + col);
#endif
      if (clear) {
        out[0] = 0;
        out[1] = 0;
      }
      else {
        out[0] = ((const uint16_t *)src)[0];
        out[1] = ((const uint16_t *)src)[1];
        src += 4;
      }
    }
  }
}

#ifdef GAME_LOOM
uint8_t v3_staff_shown;            /* any picture verb is on the screen */
extern uint8_t v3_speech_low;      /* script_v3_text.c */
void v3_speech_draw(uint8_t on);
#endif

/* Take off the pictures that no longer show, then draw those that do (verbs
 * share places, so all the clearing comes first). */
static void pv_draw(uint8_t shown)
{
  struct picverb *v;
  uint8_t i, b, pass, on;
#ifdef GAME_LOOM
  v3_staff_shown = 0;
  for (i = 0; shown && i < PV_IDS; ++i) {
    if ((PV->v[i].flags & PV_PRESENT) && PV->v[i].state) v3_staff_shown = 1;
  }
  /* speech under the picture makes way before the staff is drawn there */
  if (v3_staff_shown && v3_speech_low) v3_speech_draw(1);
#endif
  for (pass = 0; pass < 2; ++pass) {
    for (i = 0; i < PV_IDS; ++i) {
      v = &PV->v[i];
      on = shown && (v->flags & PV_PRESENT) && v->state;
      if (pass ? !on : (on || !(v->flags & PV_DRAWN))) continue;
#ifdef V3_FONTS
      /* Only what changed: the staff takes a second, and text put over a
       * picture (Loom's names of things) would go. */
      if (pass && (v->flags & (PV_DRAWN | PV_REDO)) == PV_DRAWN) continue;
      for (b = pass ? i : 0; b < PV_IDS; ++b) {     /* and what it's over or under */
        struct picverb *o = &PV->v[b];
        if (o->x < v->x + v->w && v->x < o->x + o->w &&
            o->y < v->y + (v->h >> 3) && v->y < o->y + (o->h >> 3)) o->flags |= PV_REDO;
      }
#endif
      for (b = 0; b < 2; ++b) pv_blit(v, b, (uint8_t)!pass);
      v->flags = (uint8_t)((v->flags & ~(PV_DRAWN | PV_REDO)) | (pass ? PV_DRAWN : 0));
    }
  }
}

static uint8_t pv_at(uint8_t col, uint8_t row)
{
  struct picverb *v;
  uint8_t i;
  for (i = 1; i < PV_IDS; ++i) {
    v = &PV->v[i];
    if ((v->flags & PV_PRESENT) && v->state == 1
        && col >= v->x && col < v->x + v->w
        && row >= v->y && row < v->y + (v->h >> 3)) return i;
  }
  return 0;
}

uint8_t v3_picdraw(uint8_t cmd, uint8_t id, uint16_t a, uint16_t b)
{
  uint8_t s0 = MAP_MMU(SLOT_DATA0) & 0x3F, s1 = MAP_MMU(SLOT_DATA1) & 0x3F, s2 = MAP_MMU(SLOT_DATA2) & 0x3F;
  uint8_t result = 0;

  MAP_MMU(SLOT_DATA2) = BLK_PV_A;
  if (cmd == PV_DRAW) pv_draw((uint8_t)a);
#ifdef V3_FONTS
  else if (cmd == PV_FORGET) {
    for (id = 0; id < PV_IDS; ++id) PV->v[id].flags &= ~PV_DRAWN;
  }
#endif
  else result = pv_at((uint8_t)a, (uint8_t)b);
  MAP_MMU(SLOT_DATA0) = s0;
  MAP_MMU(SLOT_DATA1) = s1;
  MAP_MMU(SLOT_DATA2) = s2;
  return result;
}
