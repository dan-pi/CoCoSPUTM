#ifndef SPUTM_V3_STRIP_COMPOSITE_H
#define SPUTM_V3_STRIP_COMPOSITE_H
#include <stdint.h>
/* Isolated prototype map: composite $0e-$12, bitmap $13-$17,
 * room mask $2a-$2b, visible mask $2c. Slots 4 and 5 are restored.
 * The current renderer and resource cache must not use these blocks while
 * this prototype map is active. Neither operation is reentrant. */
uint8_t v3_composite_copy_strip(uint8_t room_slot, uint8_t composite_slot);
/* Copy 40 mask strips from a 48-slot ring beginning at room_slot. */
uint8_t v3_view_mask_copy(uint8_t room_slot);
/* Copy a visible strip rectangle to one screen's 256-byte virtual rows.
 * screen_block must be 0 or 7, xoff is the screen's byte offset, and
 * screen_y + rows must not exceed 200. */
uint8_t v3_composite_restore(uint8_t composite_slot, uint8_t view_column,
                             uint8_t source_y, uint8_t screen_y, uint8_t rows,
                             uint8_t screen_block, uint8_t xoff);
#endif
