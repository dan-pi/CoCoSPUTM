/* SPUTM-CoCo - v3 saveLoadVars' string ranges (ScummVM
 * ScummEngine_v4::saveVars / loadVars): the saved games' names for the save
 * screen, and Indy 3's IQ points. Built for the v3 games and kept in bank 5,
 * which has the room (script.c's bank has not).
 *
 * Indy 3 keeps its IQ points (string 7, 73 bytes, one per puzzle) in a file
 * of their own: here the slot after the games' (IQ_SLOT) on the save disk.
 * A load of strings a..b that is not that fills them with the names of saved
 * games 1.. (an empty string for a slot with no game).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <stdint.h>
#include "vm.h"
#include "diskio.h"
#include "map.h"
#include "save_v3.h"
#include "actor.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "error.h"

#define IQ_SLOT 13
#define IQ_STRING 7
#define IQ_POINTS 73

extern uint8_t diskio_save_slot;
static const uint8_t magic[] = SAVE_V3_MAGIC;
static char file[9];                   /* "MM.SAV.n": n is the slot ('0' + slot) */

static void set_file(uint8_t slot)
{
  uint8_t i;
  for (i = 0; i < 7; ++i) {
    file[i] = "MM.SAV."[i];
  }
  file[7] = slot + 0x30;
  diskio_save_slot = slot;
}

#ifdef GAME_INDY3
/* ScummVM updateIQPoints: merges the episode's points (string 7) into the
 * series' (the IQ file), sets the series IQ (variable 245) and saves the file.
 * Run after the game's own IQ save and load. */
static void update_iq(void)
{
  uint8_t  ser[IQ_POINTS], i;
  uint8_t *ep = (uint8_t *)v3_str(IQ_STRING);
  uint16_t sum = 0;
  if (v3_str_size(IQ_STRING) < IQ_POINTS) {
    return;
  }
  set_file(IQ_SLOT);
  for (i = 0; i < IQ_POINTS; ++i) {
    ser[i] = 0;
  }
  if (diskio_file_exists(file)) {
    diskio_open_for_reading(file, FILE_TYPE_SEQ);
    if (diskio_verify_save()) {          /* don't write over what can't be read */
      diskio_close_for_reading();
      return;
    }
    diskio_read(ser, IQ_POINTS);
    diskio_close_for_reading();
  }
  for (i = 0; i < IQ_POINTS; ++i) {
    if (ep[i] != 0 && ep[i] != 0x40) {
      ser[i] = ep[i];
    }
    if (ser[i] != 0 && ser[i] != 0x40) {
      sum += ser[i];
      ep[i] = ser[i];
    }
  }
  vm_state.variables_lo[245] = (uint8_t)sum;
  vm_state.variables_hi[245] = (uint8_t)(sum >> 8);
  diskio_open_for_writing();
  diskio_write((uint8_t __huge *)ser, IQ_POINTS);
  diskio_close_for_writing(file, FILE_TYPE_SEQ);
}

static char *put_text(char *p, const char *t)
{
  while (*t) {
    *p++ = *t++;
  }
  return p;
}

static char *put_number(char *p, uint16_t n)
{
  uint16_t unit;
  uint8_t  d, any = 0;
  for (unit = 1000; unit; unit /= 10) {
    for (d = '0'; n >= unit; ++d) {
      n -= unit;
    }
    if (d != '0' || any || unit == 1) {
      *p++ = d;
      any = 1;
    }
  }
  return p;
}

/* ScummVM's "i" key. Variables 244 and 245 are the episode's and the series'
 * points; the series' is only as new as the last IQ save or load, so it is
 * never shown below the episode's. (No disk access here.) */
void v3_show_iq(void)
{
  uint16_t ep = vm_state.variables_lo[244] | ((uint16_t)vm_state.variables_hi[244] << 8);
  uint16_t ser = vm_state.variables_lo[245] | ((uint16_t)vm_state.variables_hi[245] << 8);
  char *p = put_text(message_buffer, "IQ Points: Episode = ");
  p = put_number(p, ep);
  p = put_text(p, ", Series = ");
  p = put_number(p, ser > ep ? ser : ep);
  *p = '\0';
  vm_say_line(0xff);
  message_color = 15;
}

/* A saved game also puts the points so far into the series' file. ScummVM
 * does that whenever points are given (script 125); here that would ask for
 * the save disk in the middle of play. */
void v3_save_iq(void)
{
  SAVE_CS_AUTO_RESTORE
  MAP_CS_DISKIO
  update_iq();
}
#endif

void vm_save_vars_strings(uint8_t save, uint8_t a, uint8_t b)
{
  uint8_t  slot, n, i;
  uint8_t  hdr[8 + SAVE_NAME_LEN];
  SAVE_CS_AUTO_RESTORE
  MAP_CS_DISKIO

#ifdef GAME_INDY3
  if (a == b && a == (save == 1 ? IQ_STRING : IQ_STRING + 2)) {
    if (v3_str_size(IQ_STRING) >= IQ_POINTS) {
      set_file(IQ_SLOT);
      if (save == 1) {
        diskio_open_for_writing();
        diskio_write((uint8_t __huge *)v3_str(IQ_STRING), IQ_POINTS);
        diskio_close_for_writing(file, FILE_TYPE_SEQ);
      }
      else if (diskio_file_exists(file)) {
        diskio_open_for_reading(file, FILE_TYPE_SEQ);
        if (!diskio_verify_save()) {
          diskio_read((uint8_t *)v3_str(IQ_STRING), IQ_POINTS);
        }
        diskio_close_for_reading();
      }
      update_iq();
    }
    return;
  }
#endif
  if (save == 1) {
    return;
  }
  for (n = a; n <= b && n >= a; ++n) {   /* (n >= a: not past 255) */
    slot = n - a + 1;
    hdr[8] = 0;
    set_file(slot);
    if (diskio_file_exists(file)) {
      diskio_open_for_reading(file, FILE_TYPE_SEQ);
      diskio_read(hdr, sizeof hdr);
      diskio_close_for_reading();
      for (i = 0; i < 7 && hdr[i] == magic[i]; ++i) {
      }
      if (i < 7 || hdr[7] != SAVE_V3_VERSION) {
        hdr[8] = 0;
      }
    }
    hdr[8 + SAVE_NAME_LEN - 1] = 0;
    v3_str_name(n, (const char *)hdr + 8);
  }
}

static void free_strings(void)
{
  v3_str_t *s;
  for (s = v3_str_tab; s < v3_str_tab + V3_STR_N; ++s) {
    free(s->p);
    s->p = 0;
  }
}

void v3_names_reset(void)
{
  v3_userput = 0;
  inventory_pos = 0;
  sentence_stack.num_entries = 0;
  free_strings();
}

/* A block of the small heap (low memory: the disk code sees it) */
static char *take(uint16_t n)
{
  char *p = (char *)malloc(n);
  if (!p) {
    fatal_error(ERR_OUT_OF_HEAP_MEMORY);
  }
  return p;
}

static void block(uint8_t loading, void *p, uint16_t n)
{
  if (loading) {
    diskio_read((uint8_t *)p, n);
  }
  else {
    diskio_write((uint8_t __huge *)p, n);
  }
}

/* A saved game's strings (ScummVM's rtString) and verbs' names (rtVerb),
 * each a length byte (0: none) and what it holds. Loading, the verbs' names
 * in vm_state are the saved game's pointers: only whether one is 0 counts.
 * The strings and names there were are freed first (reset_game_state freed
 * the names). */
void v3_names_io(uint8_t loading)
{
  v3_str_t *s;
  uint8_t i, n;
  uint16_t len;

  block(loading, &sentence_stack, sizeof sentence_stack);
  block(loading, &v3_userput, 1);
  block(loading, &ui_state, 1);
  block(loading, &inventory_pos, 1);
  if (loading) {
    free_strings();
  }
  for (s = v3_str_tab; s < v3_str_tab + V3_STR_N; ++s) {
    n = s->p ? (uint8_t)1 : (uint8_t)0;
    block(loading, &n, 1);
    if (n) {
      block(loading, s, 2);              /* id and size */
      len = (uint16_t)s->size + 3;
      if (loading) {
        s->p = take(len);
      }
      block(loading, s->p, len);
    }
  }
  for (i = 0; i < MAX_VERBS; ++i) {
    if (vm_state.verbs.name[i]) {
      n = loading ? (uint8_t)0 : (uint8_t)(strlen(vm_state.verbs.name[i]) + 1);
      block(loading, &n, 1);
      if (loading) {
        vm_state.verbs.name[i] = take(n);
      }
      block(loading, vm_state.verbs.name[i], n);
    }
  }
}

/* The value of a $FF escape in a print's text (ScummVM convertMessageToString):
 * 4 a number, 5 a verb's name, 6 an actor's or an object's name, 7 a string. dest <= end, and 8 bytes are kept past end. */
char *v3_text_escape(uint8_t kind, int16_t value, char *dest, char *end)
{
  uint8_t i;
  if (kind == 4) {
    char format[3];                      /* (this bank's own data isn't there */
    format[0] = '%';                     /*  for what is called in another) */
    format[1] = 'd';
    format[2] = 0;
    dest += sprintf(dest, format, value);
  }
  else if (kind == 7) {
    /* a loaded string keeps its escapes (4 to 7 and a variable word): expand them */
    const char *q = v3_str((uint8_t)value);
    static uint8_t depth;
    if (depth < 3) {
      ++depth;
      while (*q && dest < end) {
        uint8_t c = (uint8_t)*q++;
#ifdef SCUMM_V4
        if (c >= 0xFE && *q) {
#else
        if (c == 0xFF && *q) {
#endif
          c = (uint8_t)*q++;
          if (c > 3 && c != 8) {
            uint16_t ref = (uint8_t)q[0] | ((uint16_t)(uint8_t)q[1] << 8);
            q += 2;
            dest = v3_text_escape(c, v3_read_var_ext(ref), dest, end);
            continue;
          }
          if (c == 8) {
            continue;
          }
        }
        *dest++ = (char)c;
      }
      --depth;
    }
  }
  else if (kind == 5) {                  /* a verb's name (not a saved one) */
    for (i = 0; i < MAX_VERBS; ++i) {
      if (vm_state.verbs.id[i] == (uint8_t)value && vm_state.verbs.saveid[i] == 0 &&
          vm_state.verbs.name[i]) {
        const char *t = vm_state.verbs.name[i];
        for (; *t && dest < end; ++t) {
#ifdef SCUMM_V4
          /* a long answer's new line: 1 is one in speech too, 8 isn't */
          if ((uint8_t)*t >= 0xFE && t[1]) {
            if (*++t == 8) continue;
          }
#endif
          if (*t != '@') {
            *dest++ = *t;
          }
        }
        break;
      }
    }
  }
  else if (kind == 6) {
    if ((uint16_t)value < NUM_ACTORS) {
      for (i = 0; actors.name[value][i] && dest < end; ++i) {
        *dest++ = actors.name[value][i];
      }
    }
    else {
      dest = vm_append_object_name(value, dest);
      if (dest > end) {
        dest = end;
      }
    }
  }
  return dest;
}
