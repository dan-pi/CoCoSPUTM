/* SPUTM-CoCo - the inventory heap (heap_coco.c)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef SPUTM_HEAP_COCO_H
#define SPUTM_HEAP_COCO_H

#include "stdint.h"

/* 16K at $8000 with the near data mapped: 80 inventory objects of the
 * 90th-percentile size (165 bytes in Zak) need about 13K. */
#define INV_HEAP_SIZE 0x4000u

void *inv_malloc(uint16_t n);
void inv_free(void *p);
void inv_copy_in(void *dest, const void *src, uint16_t n);

#endif
