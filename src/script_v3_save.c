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
        diskio_read((uint8_t *)v3_str(IQ_STRING), IQ_POINTS);
        diskio_close_for_reading();
      }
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
