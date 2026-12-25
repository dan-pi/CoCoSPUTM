/* SPUTM-CoCo - memory mapping helpers (see src/map.h)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "map.h"

uint8_t *res_mapped;

void map_init(void)
{
  map_auto_depth = 0;
  UNMAP_CS
  map_ds_near();
}

void map_ds_near(void)
{
  MAP_MMU(SLOT_DATA0) = BLK_NEAR_DATA;
  MAP_MMU(SLOT_DATA1) = BLK_NEAR_DATA + 1;
  MAP_MMU(SLOT_DATA2) = BLK_NEAR_DATA + 2;
  res_mapped = (uint8_t *)DATA_WINDOW_ADDR;
}

void map_save_ds(uint8_t *saved)
{
  saved[0] = MAP_MMU(SLOT_DATA0) & 0x3F;
  saved[1] = MAP_MMU(SLOT_DATA1) & 0x3F;
  saved[2] = MAP_MMU(SLOT_DATA2) & 0x3F;
  *(uint8_t **)(saved + 3) = res_mapped;
}

void map_restore_ds(const uint8_t *saved)
{
  MAP_MMU(SLOT_DATA0) = saved[0];
  MAP_MMU(SLOT_DATA1) = saved[1];
  MAP_MMU(SLOT_DATA2) = saved[2];
  res_mapped = *(uint8_t * const *)(saved + 3);
}

static uint8_t *map_ds_block_offset(uint8_t block, uint16_t offset)
{
  MAP_MMU(SLOT_DATA0) = block;
  MAP_MMU(SLOT_DATA1) = block + 1;
  MAP_MMU(SLOT_DATA2) = block + 2;
  res_mapped = (uint8_t *)(DATA_WINDOW_ADDR + (offset & 0x1FFF));
  return res_mapped;
}

#ifndef SPUTM_BANKLINK                  /* (the engine's is in map_coco.asm) */
uint8_t *map_ds_heap_page(uint16_t page)
{
  /* 32 pages of 256 bytes per 8K block */
  return map_ds_block_offset(BLK_HEAP_FIRST + (uint8_t)(page >> 5),
                             (page & 0x1F) << 8);
}
#endif

uint8_t *map_ds_phys(uint32_t addr)
{
  return map_ds_block_offset((uint8_t)(addr >> 13), (uint16_t)addr);
}
