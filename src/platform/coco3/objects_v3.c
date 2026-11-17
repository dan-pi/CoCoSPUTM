/* SPUTM-CoCo - the SCUMM v3 games' object table (Loom, Indy 3)
 *
 * As the game's index has it (ScummVM ScummEngine_v3old::readGlobalObjects):
 * 4 bytes an object, 3 of class bits (classes 1-24, little-endian) and the
 * owner (low 4 bits) and state (high 4). 1,000 objects: 4,000 bytes, in a
 * block of its own (BLK_V3_OBJECTS), mapped into slot 4 for each access, as
 * gamedisk.c reads its directory, so the script running from the data
 * window is undisturbed. Fixed code: any bank may call it. v3 builds only.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <stdint.h>
#include "gime.h"
#include "memmap.h"
#include "objects_v3.h"

#define OBJ_SLOT 4
#define OBJ_WIN  ((uint8_t *)0x8000)

uint8_t v3_obj_byte(uint16_t obj, uint8_t k)
{
  uint8_t saved = GIME_MMU(OBJ_SLOT) & 0x3F;
  uint8_t b;
  GIME_MMU(OBJ_SLOT) = BLK_V3_OBJECTS;
  b = OBJ_WIN[(obj << 2) + k];
  GIME_MMU(OBJ_SLOT) = saved;
  return b;
}

void v3_obj_set_byte(uint16_t obj, uint8_t k, uint8_t v)
{
  uint8_t saved = GIME_MMU(OBJ_SLOT) & 0x3F;
  GIME_MMU(OBJ_SLOT) = BLK_V3_OBJECTS;
  OBJ_WIN[(obj << 2) + k] = v;
  GIME_MMU(OBJ_SLOT) = saved;
}

/* The v5-style class numbers the scripts use, as the old games store them
 * (ScummVM getClass/putClass, GF_SMALL_HEADER) */
static uint8_t old_class(uint8_t cls)
{
  cls &= 0x7F;
  switch (cls) {
  case 32: return 24;                   /* untouchable */
  case 31: return 23;                   /* player */
  case 30: return 19;                   /* x flip */
  case 29: return 18;                   /* y flip */
  default: return cls;
  }
}

uint8_t v3_obj_class(uint16_t obj, uint8_t cls)
{
  cls = old_class(cls);
  if (cls < 1 || cls > 24 || obj >= V3_NUM_OBJECTS) {
    return 0;
  }
  --cls;
  return (v3_obj_byte(obj, (uint8_t)(cls >> 3)) >> (cls & 7)) & 1;
}

void v3_obj_put_class(uint16_t obj, uint8_t cls, uint8_t set)
{
  uint8_t k, b, bit;
  cls = old_class(cls);
  if (cls < 1 || cls > 24 || obj >= V3_NUM_OBJECTS) {
    return;
  }
  --cls;
  k = (uint8_t)(cls >> 3);
  bit = (uint8_t)(1 << (cls & 7));
  b = v3_obj_byte(obj, k);
  v3_obj_set_byte(obj, k, set ? (uint8_t)(b | bit) : (uint8_t)(b & ~bit));
}

void v3_obj_clear_classes(uint16_t obj)
{
  if (obj < V3_NUM_OBJECTS) {
    v3_obj_set_byte(obj, 0, 0);
    v3_obj_set_byte(obj, 1, 0);
    v3_obj_set_byte(obj, 2, 0);
  }
}
