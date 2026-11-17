/* SPUTM-CoCo - a small sprintf
 *
 * The engine formats a number into a string in three places (a script's
 * number in a message, the disk prompt, the text rate). CMOC's sprintf
 * brings in its whole printf (about 1K) and had to live in always-mapped
 * memory; this one does %d and %u, all those need, from a bank.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <stdarg.h>
#include "util_coco.h"

int coco_sprintf(char *dst, const char *fmt, ...)
{
  va_list ap;
  char *d = dst;
  char digits[6];
  va_start(ap, fmt);
  while (*fmt) {
    if (fmt[0] == '%' && (fmt[1] == 'd' || fmt[1] == 'u')) {
      unsigned int v = va_arg(ap, unsigned int);
      uint8_t n = 0;
      if (fmt[1] == 'd' && (int)v < 0) {
        *d++ = '-';
        v = (unsigned int)-(int)v;
      }
      do {
        digits[n++] = (char)('0' + v % 10);
        v /= 10;
      } while (v);
      while (n) {
        *d++ = digits[--n];
      }
      fmt += 2;
    }
    else {
      *d++ = *fmt++;
    }
  }
  *d = 0;
  va_end(ap);
  return (int)(d - dst);
}
