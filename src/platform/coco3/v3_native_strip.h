/* Native SCUMM v3 EGA strip decoding. Source is an XOR-decoded LFL stream.
 * Destination: height rows of four packed pixels (high nibble first),
 * or one mask byte per row. Returns bytes consumed, or 0 on malformed data.
 * Each call resets decoder state and can decode an independently indexed strip.
 */
#ifndef SPUTM_V3_NATIVE_STRIP_H
#define SPUTM_V3_NATIVE_STRIP_H
#include <stdint.h>
typedef struct {
  const uint8_t *src;
  uint8_t *out;
  uint16_t len, pos, remaining;
  uint8_t height, x, y, count, pair, phase, mode, color;
} v3_image_job;
/* step returns 0 on error, 1 when more remains, 2 when finished. Each step
 * processes at most budget pixels. Source and output remain valid until done. */
uint8_t v3_native_image_begin(v3_image_job *job, const uint8_t *src,
                              uint16_t len, uint8_t height, uint8_t *out);
uint8_t v3_native_image_step(v3_image_job *job, uint16_t budget);
uint16_t v3_native_image(const uint8_t *src, uint16_t len, uint8_t height, uint8_t *out);
uint16_t v3_native_mask(const uint8_t *src, uint16_t len, uint8_t height, uint8_t *out);
/* Locate a strip in a decoded v3 room after header normalisation. mask_offset
 * is zero when no mask is present. All offsets are relative to room. */
uint8_t v3_native_room_strip(const uint8_t *room, uint16_t len, uint16_t strip,
                             uint16_t *image_offset, uint16_t *mask_offset,
                             uint8_t *height);
#endif
