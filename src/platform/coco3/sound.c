/* CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* music and PCjr effects on a sound cartridge (see sound.h)
 *
 * Bank layout (version 2): "SN", version, rate (u16, not used), count, then
 * one 4-byte entry per sound id: offset (u24 from the bank start) and kind
 * (0 none, 2 music, 4 PCjr effect). Each starts with the sound's priority
 * byte (tools/coco3/gamesound.py).
 */

#include "sound.h"
#include "gime.h"
#include "gamedisk.h"
#include "memmap.h"

extern uint8_t ssc_sel;                 /* $FF7F while the FIRQ writes to it */
#ifdef SCUMM_V3
#include "sound_found.h"
/* the overlays' write routines select it and put $FF7F back */
uint8_t opl_mpi;
void v3_probe(struct sound_found *f);   /* sound_asm.asm: the loaded overlay's */
#else
#include "sound_probe.h"
#if XSID
#include "sid_player.h"
#endif
#endif

#ifndef SSC_AY
#define SSC_AY 1
#endif

#define BANK_WINDOW_SLOT 6
#define BANK_WINDOW      ((uint8_t *)0xC000)
#define BANK_VERSION     2
#define ENTRY_SIZE       4
#define HEADER_SIZE      6
#define NUM_SOUNDS       120
#define KIND_MUSIC       2
#define KIND_PCJR_FX     4     /* an effect as its PCjr resource */

uint8_t sound_current_id;
uint8_t sound_music_id;
uint8_t sound_music_device;

static uint8_t bank;

#ifndef SCUMM_V3                        /* (v3, v4: no sound banks) */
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
#endif

#if XSID
/* xSID: a SID in a Multi-Pak slot, its registers at $FF40-$FF58 while the
 * Multi-Pak's $FF7F picks that slot (bits 0-1 = XSID_SLOT: 0 is slot 1, as
 * the xSID's demo disk has it). Everything else at $FF40-$FF5F, the floppy
 * controller above all, is in its own slot meanwhile. Voice 3 playing
 * noise makes its oscillator register ($1B) change from read to read;
 * nothing else answers like that. */
#define SID ((volatile uint8_t *)XSID_BASE)
#define MPAK_SEL (*(volatile uint8_t *)0xFF7F)
uint8_t sound_music_alt;
static uint8_t mpak_saved;

static uint8_t sid_found_slot = XSID_SLOT;

static void sid_slot(void)
{
  mpak_saved = MPAK_SEL;
  MPAK_SEL = (uint8_t)((mpak_saved & 0xFC) | sid_found_slot);
}

static void sid_unslot(void)
{
  MPAK_SEL = mpak_saved;
}

static uint8_t sid_probe_slot(void)
{
  uint8_t a, b, i, changes = 0;
  sid_slot();
  SID[0x0E] = 0xFF;                     /* voice 3: highest frequency, noise */
  SID[0x0F] = 0xFF;
  SID[0x12] = 0x80;
  for (i = 0; i < 32; ++i) {
  }
  a = SID[0x1B];
  for (i = 0; i < 16; ++i) {
    b = SID[0x1B];
    if (b != a) {
      ++changes;
    }
    a = b;
  }
  SID[0x12] = 0;
  sid_unslot();
  return changes >= 4;
}

static uint8_t sid_detect(void)
{
  uint8_t s, fdc = (uint8_t)(MPAK_SEL & 3);
  for (s = 0; s < 4; ++s) {
    if (s == fdc) {
      continue;
    }
    sid_found_slot = s;
    if (sid_probe_slot()) {
      return 1;
    }
  }
  return 0;
}

/* Probe the xSID only where it can't be the disk controller: through a
 * Multi-Pak (its $FF7F reads back what's written; the CTS bits, 4-5, are
 * the ones tried: we run from RAM) and in a slot other than the one Disk
 * BASIC left selected for $FF40-$FF5F, the controller's. Without that, the
 * probe's writes would land on the controller. $FF7F is put back. */
static uint8_t sid_safe(void)
{
  uint8_t saved = MPAK_SEL, ok;
  MPAK_SEL = (uint8_t)(saved ^ 0x30);
  ok = ((MPAK_SEL ^ saved) & 0x33) == 0x30;
  MPAK_SEL = saved;
  return ok;
}

static void sid_init(void)
{
  uint8_t r;
  sid_slot();
  for (r = 0; r < 25; ++r) {
    SID[r] = 0;
  }
  sid_unslot();
}
#endif

#ifndef PCJR_MUSIC
#define PCJR_MUSIC 1
#endif
uint8_t sound_gmc;                      /* a Games Master Cartridge: slot + 1 */
uint8_t gime_found;                     /* sound_found.h */
static uint8_t sound_ssc_here;          /* a Speech/Sound Cartridge answered */
#if PCJR_MUSIC
static uint8_t fx_priority;             /* the PCjr effect playing's priority */
#endif
static uint8_t music_priority;          /* the music playing's */
uint8_t pj_ok;                          /* the PCjr player is loaded and has a chip */
#ifdef SCUMM_V3
uint8_t sound_midi;                     /* a MIDI Maestro (for an MT-32) */
uint8_t sound_fm_here;                  /* a SuperSprite FM+ or an OPL (for the AdLib music) */
uint8_t sound_opl;                      /* it is an OPL2/3 (the Multi-Pak's) */
uint8_t sound_v3_card;                  /* for the scripts (vm.c: variable 48) */
#endif

#define PCJR_ENTRY 5
#ifdef GAME_MONKEY
/* (an MT-32 is only of use with the Roland tunes on the boot disk: Monkey
 * Island's scripts ask for nothing else then) */
#define MIDI_DETECT() (gamedisk_sounds && midi_detect())
#elif defined(GAME_LOOM)
/* (an MT-32 is only of use with the Roland upgrade's files, 82.LFL to 85.LFL:
 * its scripts ask for nothing else then) */
#include "v3_lfl_disk.h"
extern v3_lfl_disk native_lfl_disk;
static uint8_t loom_roland(void)
{
  uint32_t length;
  return v3_lfl_disk_length(&native_lfl_disk, 82, &length);
}
#define MIDI_DETECT() (loom_roland() && midi_detect())
#else
#define MIDI_DETECT() midi_detect()
#endif
uint8_t sound_init(uint8_t bank_block)
{
  bank = bank_block;
  sound_current_id = SOUND_NONE;
  sound_music_id = SOUND_NONE;
  music_hw_stop();
  /* Preference: xSID, then the SuperSprite FM+, then the Speech/Sound
   * Cartridge (looked for only without an FM+: its AY plays the PCjr's three
   * voices), else nothing. */
  sound_ssc_here = 0;
  sound_music_device = MUSIC_NONE;
#ifdef SCUMM_V3
  {
    static struct sound_found found;
    /* (boot disk entry 2: probe_ovl.c is in the MT-32's driver) */
    if (gamedisk_load(2, BLK_MUSIC_DRV, MUSIC_DRV_AT) == GAMEDISK_OK) {
      v3_probe(&found);
    }
    gime_found = found.gime;
    sound_ssc_here = found.ssc;
    ssc_sel = found.ssc_sel;
    sound_opl = found.opl;
    opl_mpi = found.opl_mpi;
    sound_fm_here = found.fm | sound_opl;
    if (found.fm) {
      sound_music_device = MUSIC_FM;
    }
    else if (sound_ssc_here && SSC_AY) {
      sound_music_device = MUSIC_SSC;
    }
  }
#else
  gime_found = gime_probe();
#if SUPERSPRITE_VM
  if (fm_detect()) {
    sound_music_device = MUSIC_FM;
    fm_init();
  }
  else
#endif
  {
    sound_ssc_here = ssc_find();
    if (sound_ssc_here && SSC_AY) {
      sound_music_device = MUSIC_SSC;
    }
  }
#endif
#if XSID
  sound_music_alt = sound_music_device;
  if (sid_safe() && sid_detect()) {
    sid_init();
    sound_music_device = MUSIC_SID;     /* preferred; the other for the rest */
  }
#endif
#if PCJR_MUSIC && !defined(SFX_OVL) && !defined(PJ_OVL)
#if XSID && !defined(SCUMM_V3)
  if (sound_music_device != MUSIC_SID || !psid_driver()) {
#endif
#if GMC
#ifdef SCUMM_V3
  pj_ok = 1;                            /* (resident) */
#else
  /* the PCjr player is DRV_PCJR.BIN, after the C64 entry: loaded into its
   * block, it finds the GMC (and mutes it: xSID or not) */
  pj_ok = gamedisk_load(GAMEDISK_SOUND(gamedisk_sounds + 1), BLK_PCJR_DRV, 0) == GAMEDISK_OK;
#endif
  if (pj_ok) {
    sound_gmc = gmc_detect();           /* the PCjr music on it, preferred */
    if (sound_gmc) {
      gmc_slot = sound_gmc - 1;
    }
    else if (!(SSC_AY && sound_ssc_here)) {
      pj_ok = 0;                        /* nothing to play it on */
    }
  }
#else
  /* (GMC=0, the default: the Games Master Cartridge is neither probed nor
   * used: no Multi-Pak slot is touched. The PCjr sound is for the SSC's AY.) */
  pj_ok = SSC_AY && sound_ssc_here;
#ifndef SCUMM_V3
  if (pj_ok) {
    pj_ok = gamedisk_load(GAMEDISK_SOUND(gamedisk_sounds + 1), BLK_PCJR_DRV, 0) == GAMEDISK_OK;
  }
#endif
#endif
#if XSID && !defined(SCUMM_V3)
  }
#endif
#endif
#ifdef SCUMM_V3
  /* the v3 games: MT-32 music first (it wins if both), then AdLib on the FM+, then PCjr */
  sound_midi = MIDI_DETECT();
#if PCJR_MUSIC && (defined(SFX_OVL) || defined(PJ_OVL))
  /* The PCjr player and the AdLib effect player share a block, so the PCjr
   * one stays only where FM won't be playing the effects (boot
   * disk entry 5). It holds the probes for the chips it plays on, so with
   * GMC=1 it is loaded to look. */
  pj_ok = (GMC || (SSC_AY && sound_ssc_here)) &&
          gamedisk_load(PCJR_ENTRY, BLK_PCJR_DRV, 0) == GAMEDISK_OK;
#if GMC
  if (pj_ok) {
    sound_gmc = gmc_detect();       /* slot + 1, or 5: an xSID in slot 1 */
    if (sound_gmc) {
      gmc_slot = sound_gmc - 1;
    }
  }
#endif
  if (sound_gmc == 5) {             /* an xSID: all the sound, as a PCjr's */
    sound_midi = 0;
    sound_fm_here = 0;
    sound_opl = 0;
    sound_music_device = MUSIC_NONE;
  }
  else if (pj_ok && (sound_fm_here ||
                     (!sound_gmc && !(SSC_AY && sound_ssc_here)))) {
    pj_ok = 0;                      /* FM's, or nothing to play it on */
    sound_gmc = 0;
  }
#endif
  /* ScummVM's VAR_SOUNDCARD: 4 Roland, 3 AdLib, 1 PCjr/Tandy, 0 speaker */
#if defined(GAME_INDY3) || defined(GAME_PASS)
  /* (these scripts know no Roland: an MT-32 reads as AdLib to them) */
  sound_v3_card = (sound_midi || sound_fm_here) ? 3 :
#else
  sound_v3_card = sound_midi ? 4 : sound_fm_here ? 3 :
#endif
                  (sound_gmc || sound_music_device == MUSIC_SSC) ? 1 : 0;
#endif
#ifdef SCUMM_V3
  return 1;
#else
  return bank_byte(0, 0) == 'S' && bank_byte(0, 1) == 'N' && bank_byte(0, 2) == BANK_VERSION;
#endif
}

#ifndef SCUMM_V3
void sound_set_bank(uint8_t bank_block)
{
  bank = bank_block;
}

uint8_t sound_available(uint8_t id)
{
  uint8_t e[ENTRY_SIZE];
  if (id >= NUM_SOUNDS) {
    return 0;
  }
  read_entry(id, e);
  return e[3] == KIND_MUSIC || e[3] == KIND_PCJR_FX;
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
#endif

#if PCJR_MUSIC
/* A PCjr effect (the DOS resource at `lo` in `hi` past block `blk`, its
 * priority `prio`) on the GMC, else the SSC's AY: a lower priority does not
 * cut a higher. 1 if it started. */
uint8_t pcjr_effect(uint8_t id, uint8_t blk, uint8_t prio, uint8_t hi, uint16_t lo)
{
  uint8_t gmc = sound_gmc != 0;
  if (!pj_ok || (!gmc && !(SSC_AY && sound_ssc_here))) {
    return 0;                       /* no chip for it */
  }
  if (pcjr_fx_on && prio < fx_priority) {
    return 0;
  }
  if (sound_music_on &&
      ((gmc && sound_music_dev == MUSIC_GMC) || (!gmc && sound_music_dev == MUSIC_SSC))) {
    if (prio < music_priority) {
      return 0;                     /* (the music on that chip matters more) */
    }
    music_hw_stop();                /* the chip's: the effect takes it */
    sound_music_id = SOUND_NONE;
  }
  pj_dev = gmc;
  fx_priority = prio;
  sound_current_id = id;
  pcjr_fx_start(blk, hi, lo);
  return 1;
}
#endif

#ifndef SCUMM_V3                        /* (v3, v4: sound_coco.c's v3_play) */
void sound_play(uint8_t id)
{
  uint8_t e[ENTRY_SIZE];
  uint16_t lo;
  if (id >= NUM_SOUNDS) {
    return;
  }
  read_entry(id, e);
  lo = ((uint16_t)e[1] << 8) | e[2];
  if (e[3] == KIND_MUSIC) {
    /* header: priority, AY stream, FM stream, (unused), SID stream,
     * PCjr resource (u24 each) */
#define MUSIC_HDR 16
    uint8_t h[MUSIC_HDR];
    uint8_t i, dev = sound_music_device, at;
    uint8_t hi;
    uint16_t slo;
    for (i = 0; i < MUSIC_HDR; ++i) {
      uint16_t a = lo + i;
      h[i] = bank_byte(e[0] + (a < lo), a);     /* carry into the top byte */
    }
#if XSID
    if (dev == MUSIC_SID && (h[10] | h[11] | h[12]) == 0) {
      dev = sound_music_alt;        /* no SID version: the other device */
    }
#endif
#if PCJR_MUSIC
    if (dev == MUSIC_SSC && !(pj_ok && (h[13] | h[14] | h[15])) && !(h[1] | h[2] | h[3])) {
      dev = MUSIC_NONE;             /* nothing here for the cartridge */
    }
#endif
    at = dev == MUSIC_SID ? 10 : dev == MUSIC_FM ? 4 : 1;
    hi = h[at];
    slo = ((uint16_t)h[at + 1] << 8) | h[at + 2];
#if PCJR_MUSIC
    if (sound_gmc && dev != MUSIC_SID && (h[13] | h[14] | h[15])) {
      music_hw_stop();              /* the DOS version's PCjr music, on its own chip */
      sound_music_id = id;
      music_priority = h[0];
      sound_music_dev = MUSIC_GMC;
      pj_dev = 1;
      pcjr_hw_start(bank, h[13], ((uint16_t)h[14] << 8) | h[15]);
      return;
    }
#endif
#if PCJR_MUSIC
    if (dev == MUSIC_SSC && pj_ok && (h[13] | h[14] | h[15])) {
      /* the DOS version's PCjr music, converted as it plays */
      music_hw_stop();
      sound_music_id = id;
      music_priority = h[0];
      sound_music_dev = dev;
      pj_dev = 0;
      pcjr_hw_start(bank, h[13], ((uint16_t)h[14] << 8) | h[15]);
      return;
    }
#endif
    if (dev == MUSIC_NONE || (hi | slo) == 0) {
      return;                       /* no version for this machine */
    }
    music_hw_stop();
    sound_music_id = id;            /* a new track replaces the old one */
    music_priority = h[0];
    sound_music_dev = dev;
    music_hw_start(bank, hi, slo);
    return;
  }
#if PCJR_MUSIC
  if (e[3] == KIND_PCJR_FX) {
    /* the DOS version's PCjr effect (as ScummVM's Player_V2: one sound at
     * a time on the chip, a lower priority not over a higher one): on the
     * GMC, else the Speech/Sound Cartridge's AY */
    uint8_t h[4], i;
    for (i = 0; i < 4; ++i) {
      uint16_t a = lo + i;
      h[i] = bank_byte(e[0] + (a < lo), a);
    }
    pcjr_effect(id, bank, h[0], h[1], ((uint16_t)h[2] << 8) | h[3]);
    return;
  }
#endif
}
#endif

void sound_stop(uint8_t id)
{
  if (sound_music_on && sound_music_id == id) {
    music_hw_stop();
    sound_music_id = SOUND_NONE;
  }
}

void sound_stop_all(void)
{
  music_hw_stop();
  sound_current_id = SOUND_NONE;
  sound_music_id = SOUND_NONE;
}

#if !(defined(SPUTM_BANKLINK) && defined(SCUMM_V3))   /* (the v3 engine uses sound_coco.c's) */
uint8_t sound_is_playing(uint8_t id)
{
  return sound_music_on != 0 && sound_music_id == id;
}
#endif

