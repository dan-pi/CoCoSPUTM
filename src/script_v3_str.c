/* SPUTM-CoCo - v3 strings (stringOps, getStringWidth, $FF 7 in text):
 * ScummVM's rtString resources, a few of them. The games keep names,
 * saved-game labels and what a player types in them. Built for the v3 games
 * and kept in the low code window (always mapped, so the bank that calls it
 * pays only for a call), with its table in the low bss.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <stdint.h>
#include <string.h>
#include "vm.h"

/* A string goes in the first free slot of STR_N, of STR_LEN-1 characters at
 * most (a longer one is cut); when all are used the last slot is taken
 * over. A string not made yet reads as empty. */
#define STR_N   4
#define STR_LEN (V3_STR_MAX + 1)
static char    str_text[STR_N][STR_LEN];
static uint8_t str_id[STR_N], str_n;
static char    str_none[1];

char *v3_str(uint8_t id, uint8_t make)
{
  uint8_t i;
  for (i = 0; i < str_n && str_id[i] != id; ++i) {
  }
  if (i == str_n) {
    if (!make) {
      return str_none;
    }
    if (str_n < STR_N) {
      ++str_n;
    }
    else {
      --i;
    }
    str_id[i] = id;
    memset(str_text[i], 0, STR_LEN);
  }
  return str_text[i];
}

/* stringOps on string id (sub as the opcode's low bits): 2 copy from a,
 * 3 set character a to b, 4 get character a (returned), 5 create (empty).
 * 6: the width in pixels (8 a character), for getStringWidth. */
uint8_t v3_str_op(uint8_t sub, uint8_t id, uint8_t a, uint8_t b)
{
  char *p = v3_str(id, sub != 6 && sub != 4);
  if (sub == 2 && a != id) {
    strcpy(p, v3_str(a, 0));
  }
  else if (sub == 3 && a < V3_STR_MAX) {
    p[a] = (char)b;
  }
  else if (sub == 4) {
    return a < V3_STR_MAX ? (uint8_t)p[a] : 0;
  }
  else if (sub == 5) {
    memset(p, 0, STR_LEN);
  }
  else if (sub == 6) {
    return (uint8_t)(strlen(p) * 8);
  }
  return 0;
}
