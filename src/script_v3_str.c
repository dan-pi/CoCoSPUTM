/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* v3 strings (stringOps, getStringWidth, $FF 7 in text):
 * ScummVM's rtString resources, made on demand from the engine's small
 * allocator (engine_bank.c): the games make a string of the length they
 * need (save-game names, the 73 IQ points of Indy 3, what a player types).
 * Built for the v3 games and kept in the low code window (always mapped, so
 * the bank that calls it pays only for a call), with its table in the low
 * bss.
 *
 * ScummVM: ScummEngine_v5::o5_stringOps / o5_getStringWidth. A string of
 * size n has n + 2 bytes it may write ("the safety area": VGA Loom writes
 * one past the end); one more keeps the end 0.
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "vm.h"
#include "save_v3.h"

/* The first ones are the original interpreter's own messages (pause, disks, the
 * save menu), which the port does not read: without them the game's strings
 * fit. (Indy 3's second trial: seven rows of letters, of which the last three
 * found no place, so every stone there was the wrong one.) */
#if defined(GAME_MONKEY)
#define STR_FIRST 22
#elif defined(GAME_INDY3)
#define STR_FIRST 7                      /* (7: the IQ points) */
#endif
#define STR_N   V3_STR_N
#define str_t   v3_str_t
#define str_tab v3_str_tab
str_t str_tab[STR_N];
static char  str_none[1];

static str_t *str_find(uint8_t id)
{
  str_t *s;
  for (s = str_tab; s < str_tab + STR_N; ++s) {
    if (s->p && s->id == id) {
      return s;
    }
  }
  return 0;
}

/* The text of string id (empty when there is none). */
char *v3_str(uint8_t id)
{
  str_t *s = str_find(id);
  return s ? s->p : str_none;
}

/* Make string id, size bytes and zeros (the old one goes). */
static str_t *str_make(uint8_t id, uint8_t size)
{
  str_t *s = str_find(id);
#ifdef STR_FIRST
  if (id < STR_FIRST) {
    return 0;
  }
#endif
  if (s) {
    free(s->p);
    s->p = 0;
  }
  else {
    for (s = str_tab; s < str_tab + STR_N && s->p; ++s) {
    }
    if (s == str_tab + STR_N) {
      return 0;
    }
  }
  s->p = (char *)malloc(size + 3);
  if (!s->p) {
    return 0;
  }
  memset(s->p, 0, size + 3);
  s->id = id;
  s->size = size;
  return s;
}

/* stringOps on string id (sub as the opcode's low bits): 2 copy from a,
 * 3 set character a to b, 4 get character a (returned), 5 create, a bytes. */
uint8_t v3_str_op(uint8_t sub, uint8_t id, uint8_t a, uint8_t b)
{
  str_t *s = str_find(sub == 2 ? a : id), *d;
  if (sub == 2) {                        /* copy: to id, from a */
    if (a != id) {
      char *keep = 0;
      uint8_t size = 0;
      if (s) {
        keep = s->p;
        size = s->size;
      }
      d = str_make(id, size);
      if (d && keep) {
        for (a = 0; (d->p[a] = keep[a]) != 0; ++a) {
        }
      }
    }
  }
  else if (sub == 5) {
    (void)str_make(id, a);
  }
  else if (s && a < s->size + 2) {
    if (sub == 3) {
      s->p[a] = (char)b;
    }
    else {
      return (uint8_t)s->p[a];
    }
  }
  return 0;
}

/* Put text into string id, as loadVars does the saved games' names: at
 * most size - 2 characters, and what is not 32..122 or is @ shows as _. A
 * string that is not there stays so. */
void v3_str_name(uint8_t id, const char *text)
{
  str_t *s = str_find(id);
  uint8_t i = 0;
  char c;
  if (s) {
    while (i + 2 < s->size && (c = text[i]) != 0) {
      s->p[i++] = c < 32 || c > 122 || c == 64 ? '_' : c;
    }
    s->p[i] = 0;
  }
}

/* The size of string id, 0 if there is none. */
uint8_t v3_str_size(uint8_t id)
{
  str_t *s = str_find(id);
  return s ? s->size : 0;
}

/* Add string id's text to dest, not past end; where dest ends. */
char *v3_str_cat(char *dest, char *end, uint8_t id)
{
  const char *q = v3_str(id);
  while (*q && dest < end) {
    *dest++ = *q++;
  }
  return dest;
}
