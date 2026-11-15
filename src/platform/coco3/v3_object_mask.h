#ifndef SPUTM_V3_OBJECT_MASK_H
#define SPUTM_V3_OBJECT_MASK_H
#include <stdint.h>
/* Apply one decoded 8-pixel mask strip to the 40 x 200 visible mask.
 * strip and y are viewport-relative; bytes above/below the viewport are
 * skipped. combine_or selects OR rather than replacement. Source must be
 * outside slot 4, and block $2c must be reserved for the v3 visible mask.
 * Restores slot 4; not reentrant. */
uint8_t v3_object_mask_apply(int16_t strip, int16_t y, uint8_t height,
                             const uint8_t *mask, uint8_t combine_or);
/* Decode and apply a plane-1 mask from an original XOR-encoded LFL object.
 * The caller must establish that the object has this plane and choose OR
 * or replacement from the original drawing flags. */
uint8_t v3_object_mask_from_lfl(uint8_t block, uint16_t offset, uint16_t len,
                                uint16_t image_at, uint16_t width, uint8_t height,
                                uint16_t strip, int16_t view_strip, int16_t y,
                                uint8_t combine_or, uint8_t *scratch,
                                uint16_t capacity, uint8_t *mask);
#endif
