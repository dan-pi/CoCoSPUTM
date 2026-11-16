#ifndef SPUTM_V3_ACTOR_MASK_H
#define SPUTM_V3_ACTOR_MASK_H
#include <stdint.h>
/* Prototype layout: visible mask $2c, actor canvases $2d-$2e.
 * Canvas is column-major, one byte per pixel. sx/sy are relative to the
 * visible room viewport. Clears covered pixels; clips to 320x200.
 * Slots 4-6 are restored. Current renderer/cache map is incompatible. */
uint8_t v3_actor_mask(uint16_t canvas_offset, uint8_t width, uint8_t height,
                      int16_t sx, int16_t sy);
#endif
