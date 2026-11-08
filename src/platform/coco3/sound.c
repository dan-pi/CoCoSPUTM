/* SPUTM-CoCo - sound effects through the 6-bit DAC (see sound.h)
 *
 * Bank layout (version 2): "SN", version, rate (u16), count, then one
 * 4-byte entry per sound id: offset (u24 from the bank start) and kind
 * (0 none, 1 effect script, 2 music stream). Scripts and streams start with
 * the sound's priority byte.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "sound.h"
#include "gime.h"

#define BANK_WINDOW_SLOT 6
#define BANK_WINDOW      ((uint8_t *)0xC000)
#define BANK_VERSION     2
#define ENTRY_SIZE       4
#define HEADER_SIZE      6
#define NUM_SOUNDS       120
#define KIND_EFFECT      1
#define KIND_MUSIC       2

#define SSC_RESET        (*(volatile uint8_t *)0xFF7D)
#define SSC_PORT         (*(volatile uint8_t *)0xFF7E)
#define SSC_DIRECT_PSG   0xAF

uint8_t sound_current_id;
uint8_t sound_music_id;

static uint8_t bank;
static uint8_t current_priority;

/* Read one byte at a 24-bit bank offset (slot 6 borrowed). */
static uint8_t bank_byte(uint8_t hi, uint16_t lo)
{
  uint8_t saved = GIME_MMU(BANK_WINDOW_SLOT) & 0x3F;
  uint8_t b;
  GIME_MMU(BANK_WINDOW_SLOT) = bank + (hi << 3) + (uint8_t)(lo >> 13);
  b = BANK_WINDOW[lo & 0x1FFF];
  GIME_MMU(BANK_WINDOW_SLOT) = saved;
  return b;
}

/* Copy one table entry out of the bank. */
static void read_entry(uint8_t id, uint8_t *e)
{
  uint16_t at = HEADER_SIZE + (uint16_t)id * ENTRY_SIZE;
  uint8_t i;
  for (i = 0; i < ENTRY_SIZE; ++i) {
    e[i] = bank_byte(0, at + i);
  }
}

/* Volume table: row v (0-31) maps a 6-bit level i to 32 + (i - 32) * v / 31,
 * rounded toward the midpoint, as a DAC byte. */
static void build_voltab(void)
{
  uint8_t *p = sound_voltab;
  uint8_t v, i;
  for (v = 0; v < 32; ++v) {
    for (i = 0; i < 64; ++i) {
      uint16_t q;
      uint8_t level;
      if (i >= 32) {
        q = (uint16_t)(i - 32) * v / 31;
        level = 32 + (uint8_t)q;
      }
      else {
        q = (uint16_t)(32 - i) * v / 31;
        level = 32 - (uint8_t)q;
      }
      *p++ = (level << 2) | 2;
    }
  }
}

/* Send one byte to the cartridge, waiting while it is busy (start-up only;
 * during play the FIRQ handler feeds it). Gives up after a while, so a
 * CoCo without the cartridge doesn't hang. */
static void ssc_send(uint8_t b)
{
  uint16_t n;
  uint8_t d;
  for (n = 0; n < 4000 && !(SSC_PORT & 0x80); ++n) {
  }
  for (d = 0; d < 20; ++d) {          /* let it finish with the last byte */
  }
  SSC_PORT = b;
}

/* Reset the Speech/Sound Cartridge and put it in direct sound-chip mode,
 * all channels silent. */
static void ssc_init(void)
{
  uint16_t n;
  SSC_RESET = 1;
  for (n = 0; n < 200; ++n) {
  }
  SSC_RESET = 0;
  for (n = 0; n < 3000; ++n) {        /* controller start-up */
  }
  ssc_send(SSC_DIRECT_PSG);
  ssc_send(7);                        /* mixer: everything off */
  ssc_send(0xFF);
  ssc_send(8);
  ssc_send(0);
  ssc_send(9);
  ssc_send(0);
  ssc_send(10);
  ssc_send(0);
}

uint8_t sound_init(uint8_t bank_block)
{
  bank = bank_block;
  sound_current_id = SOUND_NONE;
  sound_music_id = SOUND_NONE;
  music_hw_stop();
  ssc_init();
  current_priority = 0;
  sound_hw_stop();
  build_voltab();
  return bank_byte(0, 0) == 'S' && bank_byte(0, 1) == 'N' && bank_byte(0, 2) == BANK_VERSION;
}

uint8_t sound_available(uint8_t id)
{
  uint8_t e[ENTRY_SIZE];
  if (id >= NUM_SOUNDS) {
    return 0;
  }
  read_entry(id, e);
  return e[3] == KIND_EFFECT || e[3] == KIND_MUSIC;
}

uint8_t sound_is_music(uint8_t id)
{
  uint8_t e[ENTRY_SIZE];
  if (id >= NUM_SOUNDS) {
    return 0;
  }
  read_entry(id, e);
  return e[3] == KIND_MUSIC;
}

void sound_play(uint8_t id)
{
  uint8_t e[ENTRY_SIZE];
  uint16_t lo;
  uint8_t priority;
  if (id >= NUM_SOUNDS) {
    return;
  }
  read_entry(id, e);
  lo = ((uint16_t)e[1] << 8) | e[2];
  if (e[3] == KIND_MUSIC) {
    sound_music_id = id;            /* a new track replaces the old one */
    music_hw_start(bank, e[0], lo);
    return;
  }
  if (e[3] != KIND_EFFECT) {
    return;                         /* nothing for this id: stay silent */
  }
  priority = bank_byte(e[0], lo);
  if (sound_state && priority < current_priority) {
    return;                         /* a more important sound is playing */
  }
  sound_current_id = id;
  current_priority = priority;
  sound_hw_start(bank, e[0], lo);
}

void sound_stop(uint8_t id)
{
  if (sound_state && sound_current_id == id) {
    sound_hw_stop();
    sound_current_id = SOUND_NONE;
  }
  if (sound_music_on && sound_music_id == id) {
    music_hw_stop();
    sound_music_id = SOUND_NONE;
  }
}

void sound_stop_all(void)
{
  sound_hw_stop();
  music_hw_stop();
  sound_current_id = SOUND_NONE;
  sound_music_id = SOUND_NONE;
}

uint8_t sound_is_playing(uint8_t id)
{
  return (sound_state != 0 && sound_current_id == id) ||
         (sound_music_on != 0 && sound_music_id == id);
}
