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
#endif
