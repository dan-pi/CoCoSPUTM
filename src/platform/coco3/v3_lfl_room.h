#ifndef SPUTM_V3_LFL_ROOM_H
#define SPUTM_V3_LFL_ROOM_H
#include <stdint.h>
#include "v3_native_strip.h"
typedef struct {
  v3_image_job image_job;
  uint8_t block, height, state;
  uint16_t offset, len, image_at, image_limit, loaded, mask_at, capacity;
  uint8_t *scratch, *image, *mask;
} v3_lfl_strip_job;
/* begin prepares the stream; step: 0 error, 1 pending, 2 complete.
 * Buffers and original resource remain valid until complete. The image
 * budget is in pixels; mask completion processes at most 200 rows. */
uint8_t v3_lfl_strip_begin(v3_lfl_strip_job *job, uint8_t block, uint16_t offset,
                            uint16_t len, uint16_t strip, uint8_t *scratch,
                            uint16_t capacity, uint8_t *image, uint8_t *mask);
uint8_t v3_lfl_strip_step(v3_lfl_strip_job *job, uint16_t budget);
/* Original XOR-decoded room in consecutive blocks, beginning at block:offset.
 * scratch and output buffers must be outside MMU slot 4; image needs 4*height
 * bytes, mask needs height. Scratch exhaustion and malformed data return 0.
 * Mask offset detection follows the provisional v3data.room_masks convention.
 */
uint8_t v3_lfl_decode_room_strip(uint8_t block, uint16_t offset, uint16_t len,
                                 uint16_t strip, uint8_t *scratch, uint16_t capacity,
                                 uint8_t *image, uint8_t *mask, uint8_t *height);
/* Decode one original v3 object image strip from the loaded room resource.
 * image_at is resource-relative; image needs 4*height bytes. */
uint8_t v3_lfl_object_strip(uint8_t block, uint16_t offset, uint16_t len,
                            uint16_t image_at, uint16_t width, uint8_t height,
                            uint16_t strip, uint8_t *scratch, uint16_t capacity,
                            uint8_t *image);
/* Decode plane 1 of an original v3 object image. The caller supplies the
 * image's offset and dimensions from its object header. A zero mask offset
 * yields an all-zero strip. Plane presence must be established by caller. */
uint8_t v3_lfl_object_mask(uint8_t block, uint16_t offset, uint16_t len,
                           uint16_t image_at, uint16_t width, uint8_t height,
                           uint16_t strip, uint8_t *scratch, uint16_t capacity,
                           uint8_t *mask);
#endif
