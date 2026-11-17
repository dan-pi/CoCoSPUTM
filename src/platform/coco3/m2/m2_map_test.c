/* SPUTM-CoCo - M2 mapping test program (map.h on the CoCo 3)
 *
 * Runs a set of checks on map.h and stores one result byte per check in
 * map_test_result[] (1 = pass), with the count in map_test_count and
 * map_test_done set to 0xA5 at the end. tests/coco3/test_map.py runs it in
 * the headless harness and reports each result by name.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "../platform.h"
#include "map.h"

uint8_t map_test_result[32];
uint8_t map_test_count;
uint8_t map_test_done;

static void record(uint8_t ok)
{
  map_test_result[map_test_count++] = ok ? 1 : 0;
}

static uint8_t ds_is(uint8_t b0, uint8_t b1, uint8_t b2)
{
  return (MAP_MMU(SLOT_DATA0) & 0x3F) == b0 && (MAP_MMU(SLOT_DATA1) & 0x3F) == b1 &&
         (MAP_MMU(SLOT_DATA2) & 0x3F) == b2;
}

static uint8_t cs_is(uint8_t b)
{
  return (MAP_MMU(SLOT_CODE_WINDOW) & 0x3F) == b;
}

/* Auto-restore with an early and a late return path and a 16-bit result. */
static uint16_t auto_ds_returns(uint8_t early)
{
  SAVE_DS_AUTO_RESTORE
  map_ds_heap_page(64);
  if (early) {
    return 0x1234;
  }
  map_ds_heap_page(96);
  return 0xBEEF;
}

/* No locals of its own, returns from inside a loop. */
static uint8_t auto_ds_loop(void)
{
  SAVE_DS_AUTO_RESTORE
  uint8_t i;
  for (i = 0; i < 10; ++i) {
    map_ds_heap_page(i * 32);
    if (i == 3) {
      return i;
    }
  }
  return 0xFF;
}

static uint8_t inner_seen_depth;

static uint8_t inner_both(void)
{
  SAVE_DS_AUTO_RESTORE
  SAVE_CS_AUTO_RESTORE
  inner_seen_depth = map_auto_depth;
  map_ds_heap_page(160);
  MAP_CS_GFX
  return 7;
}

static uint8_t outer_ds_ok_after_inner;

static uint8_t outer(void)
{
  SAVE_DS_AUTO_RESTORE
  uint8_t r;
  map_ds_heap_page(32);
  r = inner_both();
  /* inner restored DS to what outer had mapped (page 32 = block $21) */
  outer_ds_ok_after_inner = ds_is(BLK_HEAP_FIRST + 1, BLK_HEAP_FIRST + 2, BLK_HEAP_FIRST + 3)
                            && cs_is(BLK_MOD_SCRIPT);
  return r + 1;
}

int main(void)
{
  uint8_t b;
  uint8_t *p;

  platform_init();
  map_test_count = 0;

  /* Each heap block filled with its own block number. */
  for (b = 0; b < BLK_HEAP_COUNT; ++b) {
    mmu_fill_block(BLK_HEAP_FIRST + b, BLK_HEAP_FIRST + b);
  }
  map_init();

  /* 0: map_init leaves near data and the script module mapped */
  record(ds_is(BLK_NEAR_DATA, BLK_NEAR_DATA + 1, BLK_NEAR_DATA + 2) && cs_is(BLK_MOD_SCRIPT));

  /* 1-3: heap pages map to the right block and offset, 16K visible */
  p = map_ds_heap_page(0);
  record(p == (uint8_t *)0x8000 && *p == BLK_HEAP_FIRST && p[0x3FFF] == BLK_HEAP_FIRST + 1);
  p = map_ds_heap_page(31);
  record(p == (uint8_t *)0x9F00 && *p == BLK_HEAP_FIRST && p[0x100] == BLK_HEAP_FIRST + 1 &&
         p[0x3FFF] == BLK_HEAP_FIRST + 2);
  p = map_ds_heap_page(100);    /* block 3, offset 4 pages */
  record(p == (uint8_t *)0x8400 && *p == BLK_HEAP_FIRST + 3 && res_mapped == p &&
         ds_is(BLK_HEAP_FIRST + 3, BLK_HEAP_FIRST + 4, BLK_HEAP_FIRST + 5));

  /* 4: map_ds_phys */
  p = map_ds_phys((uint32_t)(BLK_HEAP_FIRST + 2) * 0x2000 + 0x123);
  record(p == (uint8_t *)0x8123 && *p == BLK_HEAP_FIRST + 2);

  /* 5: SAVE_DS / RESTORE_DS */
  map_ds_heap_page(0);
  {
    SAVE_DS
    map_ds_heap_page(200);
    RESTORE_DS
  }
  record(ds_is(BLK_HEAP_FIRST, BLK_HEAP_FIRST + 1, BLK_HEAP_FIRST + 2));

  /* 6: SAVE_CS / RESTORE_CS */
  {
    SAVE_CS
    MAP_CS_DISKIO
    record(cs_is(BLK_MOD_DISKIO));
    RESTORE_CS
  }
  /* 7 */
  record(cs_is(BLK_MOD_SCRIPT));

  /* 8-9: auto restore, early and late return, return value kept */
  map_ds_near();
  record(auto_ds_returns(1) == 0x1234 && ds_is(BLK_NEAR_DATA, BLK_NEAR_DATA + 1, BLK_NEAR_DATA + 2));
  record(auto_ds_returns(0) == 0xBEEF && ds_is(BLK_NEAR_DATA, BLK_NEAR_DATA + 1, BLK_NEAR_DATA + 2));

  /* 10: return from inside a loop */
  record(auto_ds_loop() == 3 && ds_is(BLK_NEAR_DATA, BLK_NEAR_DATA + 1, BLK_NEAR_DATA + 2));

  /* 11-13: nested, both kinds, unwound in order */
  record(outer() == 8 && ds_is(BLK_NEAR_DATA, BLK_NEAR_DATA + 1, BLK_NEAR_DATA + 2) &&
         cs_is(BLK_MOD_SCRIPT));
  record(outer_ds_ok_after_inner);
  record(inner_seen_depth == 3);

  /* 14: restore stack empty again */
  record(map_auto_depth == 0);

  map_test_done = 0xA5;
  for (;;) {
  }
  return 0;
}
