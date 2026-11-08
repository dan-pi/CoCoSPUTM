/* SPUTM-CoCo - fixed-width integer types for CMOC
 *
 * CMOC ships no <stdint.h>. Its char is 8 bits, int is 16 bits and
 * long is 32 bits, which is all the engine needs.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef SPUTM_STDINT_H
#define SPUTM_STDINT_H

/* CMOC ignores `volatile` with a warning. Its generated code reloads a
 * global on every access (checked in platform_wait_vsync's loop), so
 * hardware registers and IRQ counters behave as volatile anyway. Recheck
 * this if a newer CMOC adds optimisations. */
#ifdef _CMOC_VERSION_
#define volatile
#endif

typedef signed char    int8_t;
typedef unsigned char  uint8_t;
typedef int            int16_t;
typedef unsigned int   uint16_t;
typedef long           int32_t;
typedef unsigned long  uint32_t;

#define INT8_MIN   (-128)
#define INT8_MAX   127
#define UINT8_MAX  255
#define INT16_MIN  (-32767 - 1)
#define INT16_MAX  32767
#define UINT16_MAX 65535U

#endif
