/* Monkey Island's files on the disks (v4_lec.c). */
#pragma once

#include <stdint.h>

/* kinds, as v4_lec_core.h has them */
#define V4_LEC_SCRIPT 0
#define V4_LEC_COSTUME 2
#define V4_LEC_ROOM 3

uint8_t v4_lec_index(void);                        /* 0: not Monkey Island's files */
uint16_t v4_lec_find(uint8_t kind, uint8_t id);    /* its length, 0: none */
uint16_t v4_lec_load(uint16_t start);               /* what was found, into the heap */
/* sound `id`'s PCjr track into the blocks from `block`; its length, 0: none */
uint16_t v4_lec_sound(uint8_t id, uint8_t block, uint16_t limit);
