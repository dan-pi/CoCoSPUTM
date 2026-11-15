#ifndef SPUTM_V3_LFL_ROOM_H
#define SPUTM_V3_LFL_ROOM_H
#include <stdint.h>
/* Original XOR-encoded room in consecutive blocks, beginning at block:offset.
 * scratch and output buffers must be outside MMU slot 4; image needs 4*height
 * bytes, mask needs height. Scratch exhaustion and malformed data return 0.
 * Mask offset detection follows the provisional v3data.room_masks convention.
 */
uint8_t v3_lfl_decode_room_strip(uint8_t block, uint16_t offset, uint16_t len,
                                 uint16_t strip, uint8_t *scratch, uint16_t capacity,
                                 uint8_t *image, uint8_t *mask, uint8_t *height);
#endif
