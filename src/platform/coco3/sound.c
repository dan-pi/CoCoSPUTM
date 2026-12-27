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
#include "gamedisk.h"
#include "memmap.h"

#ifndef SSC_SLOT
#define SSC_SLOT 0                      /* Multi-Pak slot 1-4; 0: look for it */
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
#define KIND_EFFECT      1
#define KIND_MUSIC       2
#define KIND_LOOPED      3     /* an effect that plays until stopped (engine banks) */
#define KIND_PCJR_FX     4     /* an effect as its PCjr resource (no DAC sound) */

#define SSC_RESET        (*(volatile uint8_t *)0xFF7D)
#define SSC_PORT         (*(volatile uint8_t *)0xFF7E)
#define SSC_DIRECT_PSG   0xAF

/* SuperSprite FM+, native jumper setting */
#define OPLL_REG         (*(volatile uint8_t *)0xFF76)
#define OPLL_DATA        (*(volatile uint8_t *)0xFF77)
#define SSG_ADDR         (*(volatile uint8_t *)0xFF7C)
#define SSG_DATA         (*(volatile uint8_t *)0xFF7D)

uint8_t sound_current_id;
uint8_t sound_music_id;
uint8_t sound_music_device;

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

#if DAC_SOUND
/* Volume table: row v (0-31) maps a 6-bit level i to 32 + (i - 32) * v / 31,
 * rounded toward the midpoint, as a DAC byte. */
static void build_voltab(void)
{
  uint8_t *p = sound_voltab;
  uint8_t v, i;
  uint16_t n;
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
  /* mixing: one voice's signed share, |i - 32| * v / 62 rounded down,
   * which is half the volume table's step (floor(floor(a/31)/2) =
   * floor(a/62)), and the clamp from a mix sum (-128..127, stored from
   * offset 128) to a DAC byte */
  {
    uint8_t *src = sound_voltab;
    p = (uint8_t *)sound_mixtab;
    for (n = 0; n < 2048; ++n) {
      uint8_t level = *src++ >> 2;
      *p++ = level >= 32 ? (uint8_t)((level - 32) >> 1) : (uint8_t)(0 - ((32 - level) >> 1));
    }
  }
  for (n = 0; n < 256; ++n) {
    int16_t sum = (int16_t)n - 128 + 32;
    uint8_t level = sum < 0 ? 0 : sum > 63 ? 63 : (uint8_t)sum;
    sound_clamptab[n] = (level << 2) | 2;
  }
}
#endif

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

/* The Speech/Sound Cartridge is taken to be one modified for 1.79 MHz: an
 * unmodified one plays an octave high and may distort.
 *
 * Reset it and put it in direct sound-chip mode,
 * all channels silent. Returns 0 if it isn't there: after a reset its
 * status reads ready with bits 0-4 set; an empty cartridge port doesn't. */
static uint8_t ssc_init(void)
{
  uint16_t n;
  uint8_t status;
  SSC_RESET = 1;
  for (n = 0; n < 200; ++n) {
  }
  SSC_RESET = 0;
  for (n = 0; n < 3000; ++n) {        /* controller start-up */
  }
  status = SSC_PORT;
  if ((status & 0x9F) != 0x9F || (SSC_PORT & 0x9F) != 0x9F) {
    return 0;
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
  return 1;
}

#if SUPERSPRITE_VM
/* The SuperSprite's YM2149 keeps what is written to its registers; nothing
 * else answers at $FF7C/$FF7D like that. Both test values keep bit 0 clear:
 * on a Speech/Sound Cartridge $FF7D is the reset line. */
static uint8_t fm_detect(void)
{
  uint8_t ok;
  SSG_ADDR = 2;
  SSG_DATA = 0x5A;
  SSG_ADDR = 2;
  ok = SSG_DATA == 0x5A;
  SSG_ADDR = 2;
  SSG_DATA = 0xA4;
  SSG_ADDR = 2;
  ok = ok && SSG_DATA == 0xA4;
  SSG_ADDR = 2;
  SSG_DATA = 0;
  return ok;
}

static void opll_write(uint8_t reg, uint8_t value)
{
  uint8_t d;
  OPLL_REG = reg;
  OPLL_DATA = value;
  for (d = 0; d < 4; ++d) {             /* the chip needs 23.5 us */
  }
}

/* SuperSprite FM+: YM2413 silent, its YM2149 silent too. */
static void fm_init(void)
{
  uint8_t r;
  opll_write(0x0E, 0);
  for (r = 0x20; r <= 0x28; ++r) {
    opll_write(r, 0);
  }
  for (r = 8; r <= 10; ++r) {
    SSG_ADDR = r;
    SSG_DATA = 0;
  }
}

#endif /* SUPERSPRITE_VM */

#if defined(SCUMM_V3) && !XSID
/* An OPL2/OPL3 (the Multi-Pak's YMF262): address/status at $FF50, data at
 * $FF51 (the AdLib's way, as I take the card to have it; untested on one).
 * The AdLib detection: both timers' flags clear after a reset, and timer 1
 * (started at its fastest) sets its flag, bits 7 and 6 of the status. In
 * the OPL3's OPL2 mode, which is how the chip starts. */
#define OPL_A (*(volatile uint8_t *)0xFF50)
#define OPL_D (*(volatile uint8_t *)0xFF51)

static void opl_put(uint8_t reg, uint8_t value)
{
  uint8_t d;
  OPL_A = reg;
  for (d = 0; d < 3; ++d) {
  }
  OPL_D = value;
  for (d = 0; d < 20; ++d) {            /* the chip needs 23 us */
  }
}

/* 0, or what $FF7F must hold while the chip is written: the MEGAmini has
 * its YMF262 in a "virtual slot" 5 (/SCS nibble 0100). The overlays' write
 * routines select it and put $FF7F back (opll_player.asm, ovl_sfx.asm). */
uint8_t opl_mpi;

static uint8_t opl_probe(void)
{
  uint8_t s1, s2, d, r;
  opl_put(4, 0x60);
  opl_put(4, 0x80);
  s1 = OPL_A;
  opl_put(2, 0xFF);
  opl_put(4, 0x21);
  for (d = 0; d < 250; ++d) {           /* 80 us */
  }
  for (d = 0; d < 250; ++d) {
  }
  s2 = OPL_A;
  opl_put(4, 0x60);
  opl_put(4, 0x80);
  if ((s1 & 0xE0) != 0 || (s2 & 0xE0) != 0xC0) {
    return 0;
  }
  for (r = 0xB0; r <= 0xB8; ++r) {      /* every voice off */
    opl_put(r, 0);
  }
  return 1;
}

/* As it stands (a card in a slot), then as a MEGAmini's, whose audio is also
 * sent back to the cartridge port ($FF42 in virtual slot 16). Not tried on
 * one. Skipped with the floppy in slot 1: an MPI without virtual slots would
 * read 0100 as slot 1. */
static uint8_t opl_detect(void)
{
  uint8_t saved, found;
  opl_mpi = 0;
  if (opl_probe()) {
    return 1;
  }
  saved = *(volatile uint8_t *)0xFF7F;
  if (!(saved & 3)) {
    return 0;
  }
  opl_mpi = (uint8_t)((saved & 0xF0) | 0x04);
  *(volatile uint8_t *)0xFF7F = opl_mpi;
  found = opl_probe();
  if (found) {
    *(volatile uint8_t *)0xFF7F = (uint8_t)((saved & 0xF0) | 0x0F);
    *(volatile uint8_t *)0xFF42 = 0x04;
  }
  else {
    opl_mpi = 0;
  }
  *(volatile uint8_t *)0xFF7F = saved;
  return found;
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

static void sid_slot(void)
{
  mpak_saved = MPAK_SEL;
  MPAK_SEL = (uint8_t)((mpak_saved & 0xFC) | XSID_SLOT);
}

static void sid_unslot(void)
{
  MPAK_SEL = mpak_saved;
}

static uint8_t sid_detect(void)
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
  return ok && (saved & 3) != XSID_SLOT;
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

extern uint8_t ssc_sel;                 /* $FF7F while the FIRQ writes to it */

/* Find the Speech/Sound Cartridge, in a Multi-Pak too. There its sound comes
 * out only while bits 4-5 of $FF7F pick its slot, so they are left that way;
 * bits 0-1 (the floppy controller's) are put back. SSC_SLOT forces a slot. */
static uint8_t ssc_find(void)
{
  uint8_t saved = *(volatile uint8_t *)0xFF7F;
  uint8_t i, slot, mpi;
  *(volatile uint8_t *)0xFF7F = (uint8_t)(saved ^ 0x30);
  mpi = ((*(volatile uint8_t *)0xFF7F ^ saved) & 0x33) == 0x30;
  *(volatile uint8_t *)0xFF7F = saved;
  ssc_sel = saved;
  if (!mpi) {
    return ssc_init();
  }
  for (i = 0; i < 4; ++i) {
    slot = i < 2 ? (uint8_t)(1 - i) : i;     /* slots 2, 1, 3, 4 */
    if (SSC_SLOT ? slot != (uint8_t)(SSC_SLOT - 1) : slot == (saved & 3)) {
      continue;
    }
    ssc_sel = (uint8_t)((saved & 0xCC) | (slot << 4) | slot);
    *(volatile uint8_t *)0xFF7F = ssc_sel;
    if (ssc_init()) {
      *(volatile uint8_t *)0xFF7F = (uint8_t)((saved & 0xCF) | (slot << 4));
      return 1;
    }
  }
  *(volatile uint8_t *)0xFF7F = saved;
  ssc_sel = saved;
  return 0;
}

#ifdef GAME_MONKEY
#define PCJR_ENTRY 4                    /* (boot disk: no AdLib effect player) */
/* Monkey Island's AdLib and Roland music is not played yet, so its sound is
 * the PCjr's: an FM+ is left alone and the SSC looked for past it. */
#define FM_DETECT() 0
#define MIDI_DETECT() 0
#define OPL_DETECT() 0
#else
#define PCJR_ENTRY 5
#define FM_DETECT() fm_detect()
#define MIDI_DETECT() midi_detect()
#define OPL_DETECT() opl_detect()
#endif
uint8_t sound_init(uint8_t bank_block)
{
  bank = bank_block;
  sound_current_id = SOUND_NONE;
  sound_music_id = SOUND_NONE;
  music_hw_stop();
  /* Preference: xSID, then the SuperSprite FM+, then the Speech/Sound
   * Cartridge (looked for only without an FM+: its AY plays the PCjr's three
   * voices), else the DAC. */
  sound_ssc_here = 0;
  sound_music_device = MUSIC_NONE;      /* music on the DAC where there is a DAC version */
#if SUPERSPRITE_VM
  if (FM_DETECT()) {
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
#if XSID
  sound_music_alt = sound_music_device;
  if (sid_safe() && sid_detect()) {
    sid_init();
    sound_music_device = MUSIC_SID;     /* preferred; the other for the rest */
  }
#endif
#if PCJR_MUSIC && !defined(SFX_OVL) && !defined(PJ_OVL)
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
#endif
#ifdef SCUMM_V3
  /* the v3 games: MT-32 music first (it wins if both), then AdLib on the FM+, then PCjr */
  sound_midi = MIDI_DETECT();
#if SUPERSPRITE_VM
  sound_fm_here = sound_music_device == MUSIC_FM || FM_DETECT();
  if (sound_fm_here && sound_music_device != MUSIC_FM) {
    fm_init();
  }
#endif
#if defined(SCUMM_V3) && !XSID
  sound_opl = OPL_DETECT();
  if (sound_opl) {
    sound_fm_here = 1;
  }
#endif
#if PCJR_MUSIC && (defined(SFX_OVL) || defined(PJ_OVL))
  /* Loom, Indy 3: the PCjr player and the AdLib effect player share a block,
   * so the PCjr one stays only where FM won't be playing the effects (boot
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
  else if (pj_ok && ((!sound_midi && sound_fm_here) ||
                     (!sound_gmc && !(SSC_AY && sound_ssc_here)))) {
    pj_ok = 0;                      /* FM's, or nothing to play it on */
    sound_gmc = 0;
  }
#endif
  /* ScummVM's VAR_SOUNDCARD: 4 Roland, 3 AdLib, 1 PCjr/Tandy, 0 speaker */
#ifdef GAME_INDY3
  /* (Indy 3's scripts know no Roland: an MT-32 reads as AdLib to them) */
  sound_v3_card = (sound_midi || sound_fm_here) ? 3 :
#else
  sound_v3_card = sound_midi ? 4 : sound_fm_here ? 3 :
#endif
                  (sound_gmc || sound_music_device == MUSIC_SSC) ? 1 : 0;
#endif
  current_priority = 0;
  sound_hw_stop();
#if DAC_SOUND
  build_voltab();
#endif
  return bank_byte(0, 0) == 'S' && bank_byte(0, 1) == 'N' && bank_byte(0, 2) == BANK_VERSION;
}

uint8_t sound_is_looped(uint8_t id)
{
  uint8_t e[ENTRY_SIZE];
  if (id >= NUM_SOUNDS) {
    return 0;
  }
  read_entry(id, e);
  return e[3] == KIND_LOOPED;
}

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
  return e[3] == KIND_EFFECT || e[3] == KIND_MUSIC || e[3] == KIND_LOOPED || e[3] == KIND_PCJR_FX;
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

#ifdef SCUMM_V3
/* (v3: the music and effects start in sound_coco.c; no directory) */
void sound_play(uint8_t id)
{
  (void)id;
}
#else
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
    /* header: priority, AY stream, FM stream, DAC script, SID stream,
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
    at = dev == MUSIC_SID ? 10 : dev == MUSIC_FM ? 4 : dev == MUSIC_SSC ? 1 : 7;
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
    if ((hi | slo) == 0) {
      return;                       /* no version for this machine */
    }
    if (dev == MUSIC_NONE) {
#if !DAC_SOUND
      return;                       /* (no DAC sound in this build) */
#else
      /* the DAC version plays like an effect, taking the DAC */
      if (sound_state && h[0] < current_priority) {
        return;
      }
      sound_current_id = id;
      current_priority = h[0];
      sound_hw_start(bank, hi, slo);
      return;
#endif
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
  if (e[3] != KIND_EFFECT && e[3] != KIND_LOOPED) {
    return;                         /* nothing for this id: stay silent */
  }
#if !DAC_SOUND
  return;                           /* effects are DAC samples: none in this build */
#else
  priority = bank_byte(e[0], lo);
  if (sound_state && priority < current_priority) {
    return;                         /* a more important sound is playing */
  }
  sound_current_id = id;
  current_priority = priority;
  sound_hw_start(bank, e[0], lo);
#endif
}
#endif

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

#if !(defined(SPUTM_BANKLINK) && defined(SCUMM_V3))   /* (the v3 engine uses sound_coco.c's) */
uint8_t sound_is_playing(uint8_t id)
{
  return (sound_state != 0 && sound_current_id == id) ||
         (sound_music_on != 0 && sound_music_id == id);
}
#endif

