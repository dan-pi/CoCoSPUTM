/* Native SCUMM v3 EGA strip decoding. Source is an XOR-$FF LFL stream.
 * Destination: height rows of four packed pixels (high nibble first),
 * or one mask byte per row. Returns bytes consumed, or 0 on malformed data.
 * Each call resets decoder state and can decode an independently indexed strip.
 */
#ifndef SPUTM_V3_NATIVE_STRIP_H
#define SPUTM_V3_NATIVE_STRIP_H
#include <stdint.h>
uint16_t v3_native_image(const uint8_t *src, uint16_t len, uint8_t height, uint8_t *out);
uint16_t v3_native_mask(const uint8_t *src, uint16_t len, uint8_t height, uint8_t *out);
#endif
