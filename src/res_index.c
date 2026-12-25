/* The resource heap's id-per-page table (resource.c's alone) as its own unit,
 * so that the v3 builds can keep it in resource.c's code bank: their fixed
 * data is full.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */
#include <stdint.h>

uint8_t page_res_index[256];
