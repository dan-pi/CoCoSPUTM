/* SPUTM-CoCo - C64 characters in the DOS game (c64_costume.c, gfx_coco.c,
 * actor_asm.asm; Makefile C64ACTORS=1). */
#ifndef SPUTM_C64_COSTUME_H
#define SPUTM_C64_COSTUME_H

#include <stdint.h>

/* Convert the resource at block:offset if it is a C64 costume; 0 if not. */
uint8_t c64_costume(uint8_t block, uint16_t offset, uint16_t length);

/* Set for the actor being drawn: its canvas columns are 2 pixels wide. */
extern uint8_t c64_half;

#endif
