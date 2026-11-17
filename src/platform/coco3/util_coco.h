/* SPUTM-CoCo - util.h for CMOC
 *
 * MEGASPUTM's util.h leans on Calypsi and GNU extensions (statement
 * expressions, inline 6502 assembly, __typeof__, far and huge pointers,
 * zero-page attributes). src/util.h includes this file instead when built
 * with CMOC; the macro and function names are the same, so the logic files
 * keep their shape.
 *
 * Far and huge pointers: on the MEGA65 they reach beyond the CPU's 64K. On
 * the CoCo 3 everything outside the CPU view is reached by mapping MMU
 * blocks into the data window (map.h), so the qualifiers are dropped and
 * the few places that used real far addresses are rewritten.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef SPUTM_UTIL_COCO_H
#define SPUTM_UTIL_COCO_H

#include "error.h"
#include <stdint.h>

/* ---- compiler extensions ------------------------------------------- */
#define __far
#define __huge
#define __task
#define __attribute__(x)
#define inline
#ifndef NULL
#define NULL ((void *)0)
#endif
typedef uint16_t uintptr_t;

/* ---- memory access ----------------------------------------------------- */
#define POKE(X, Y) (*(uint8_t *)(X)) = (Y)
#define POKE16(X, Y) (*(uint16_t *)(X)) = (Y)
#define PEEK(X) (*(uint8_t *)(X))
#define PEEK16(X) (*(uint16_t *)(X))

#define NEAR_U8_PTR(X) ((uint8_t *)(X))
#define NEAR_I8_PTR(X) ((int8_t *)(X))
#define NEAR_U16_PTR(X) ((uint16_t *)(X))
#define NEAR_I16_PTR(X) ((int16_t *)(X))
#define NEAR_U32_PTR(X) ((uint32_t *)(X))
#define NEAR_I32_PTR(X) ((int32_t *)(X))
#define NEAR_VU8_PTR(X) NEAR_U8_PTR(X)
#define NEAR_VU16_PTR(X) NEAR_U16_PTR(X)

#define FAR_U8_PTR(X) NEAR_U8_PTR(X)
#define FAR_U16_PTR(X) NEAR_U16_PTR(X)
#define HUGE_U8_PTR(X) NEAR_U8_PTR(X)
#define HUGE_U16_PTR(X) NEAR_U16_PTR(X)
#define HUGE_U32_PTR(X) NEAR_U32_PTR(X)

#define LSB(X)   ((uint8_t)(X))
#define MSB(X)   ((uint8_t)((uint16_t)(X) >> 8))
#define LSB16(X) ((uint16_t)(X))

#define U8(x)  ((uint8_t)(x))
#define U16(x) ((uint16_t)(x))
#define U32(x) ((uint32_t)(x))
#define I8(x)  ((int8_t)(x))
#define I16(x) ((int16_t)(x))
#define I32(x) ((int32_t)(x))

/* Arguments are never expressions with side effects in the engine. */
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) ((a) < (b) ? (a) : (b))

/* Stops the engine and shows the error number (util_coco.c). */
void fatal_error_int(uint8_t err);
#define fatal_error(err) fatal_error_int((uint8_t)(err));

#define abs8(x) ((uint8_t)((int8_t)(x) < 0 ? -(int8_t)(x) : (int8_t)(x)))
#define make16(low, high) ((uint16_t)(((uint16_t)U8(high) << 8) | U8(low)))
#define hw_mul16(a, b) ((uint16_t)((uint16_t)(a) * (uint16_t)(b)))
#define i16_div_by_8(x) ((int16_t)(((int16_t)(x) < 0 ? (int16_t)(x) + 7 : (int16_t)(x)) >> 3))
#define i16_div_by_256(x) ((int16_t)(((int16_t)(x) < 0 ? (int16_t)(x) + 255 : (int16_t)(x)) >> 8))

/* 8-bit pseudo-random number (the MEGA65 has a hardware generator). */
uint8_t util_random(void);

/* Engine implementations of the upstream interrupt intrinsics. */
void __disable_interrupts(void);
void __enable_interrupts(void);

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

/* sprintf without CMOC's printf (util_coco.c): %d and %u only */
int coco_sprintf(char *dst, const char *fmt, ...);
#define sprintf coco_sprintf
#define debug_out(...)
#define debug_out2(...)

#include <cmoc.h>   /* memcpy, memset, memcmp, strlen */

#endif

