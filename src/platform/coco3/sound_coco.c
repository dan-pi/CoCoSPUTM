/* SPUTM-CoCo - the game's sound calls (src/sound.h) on the CoCo's player
 *
 * Each sound is stored on the game disks as a bank of its own holding one
 * entry (gamesound.single_bank, placed by mkgamedisks.py --sounds next to
 * its room). Playing one loads it, if it isn't already, into the sound area
 * (memmap.h: BLK_SOUND_AREA, 48K) on a block boundary, points the player at
 * it and plays entry 0. Loaded sounds stay until their blocks are needed;
 * the effect and the music playing are never pushed out.
 *
 * A sound whose disk isn't the one in the drive is skipped rather than
 * asking for a disk swap in the middle of play.
 *
 * Effects play on the 6-bit DAC; music plays on a SuperSprite FM+ when
 * sound_init found one (sound.c) and is silent otherwise. The player
 * itself (sound.c, sound_asm.asm) lives in this bank (bank 4) with this
 * file; only its FIRQ handler (sound_firq.asm) and the bytes it reads are
 * in always-mapped memory. The 60 Hz interrupt calls sound_coco_tick.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "sound.h"
#include "memmap.h"
#include "gamedisk.h"
#include "sid_player.h"

/* sound.h renamed the player's functions to snd_*; the names are the
 * game's again from here on. */
#undef sound_init
#undef sound_play
#undef sound_stop
#undef sound_stop_all
#undef sound_is_playing
#undef sound_available
#undef sound_is_music

#define LOADED_MAX 6

static uint8_t l_id[LOADED_MAX];         /* engine sound id, SOUND_NONE free */
static uint8_t l_blk[LOADED_MAX];        /* first block, 0-5 in the area */
static uint8_t l_n[LOADED_MAX];          /* blocks */
static uint8_t l_next;                   /* where the next one goes */
static uint8_t effect_id = SOUND_NONE;   /* engine ids playing */
static uint8_t music_id = SOUND_NONE;
static uint8_t effect_looped;            /* the effect playing loops forever */
#ifdef SCUMM_V3
static uint8_t music_v3;                 /* music_id is a v3 version (cached as $80 | id) */
#define MUSIC_CACHED() (music_v3 ? (uint8_t)(0x80 | music_id) : music_id)
#else
#define MUSIC_CACHED() music_id
#endif
uint8_t sound_coco_ready;
/* With an xSID (XSID=1, one found): the C64 versions' sounds play on it,
 * through their own driver (sid_glue.asm), from the C64 sound blob, kept in
 * the sound area's first SID_BLOCKS blocks; any sound the C64 data lacks
 * plays as before, from the rest of the area. */
#define SID_BLOCKS 3
#if XSID
static uint8_t sid_on;
#define SID_HAS(id) (sid_on && psid_has(id))
#else
#define sid_on 0
#define SID_HAS(id) 0
#define psid_start(id)
#define psid_stop(id)
#define psid_playing(id) 0
#define psid_stop_music()
#define psid_stop_all()
#define psid_tick()
#endif
uint8_t sound_coco_wanted;               /* last id asked for (test scripts) */                /* read by the interrupt (engine_coco.c) */

void diskio_motor_used(void);
void diskio_cache_drop_block(uint8_t block);
uint16_t diskio_native_sound(uint8_t id, uint8_t block, uint8_t max);
#if defined(GAME_LOOM) || defined(GAME_INDY3)
uint8_t v3_native_roland(uint8_t block);
uint8_t v3_native_priority(uint8_t block);
#endif

#if defined(SCUMM_V3) && defined(SCUMM_V3_NATIVE_LFL)
static void v3_driver(void);
#endif

void sound_coco_init(void)
{
  uint8_t i;
  for (i = 0; i < LOADED_MAX; ++i) {
    l_id[i] = SOUND_NONE;
  }
  snd_init(BLK_SOUND_AREA);              /* finds the FM+, builds the tables */
#if XSID
  if (sound_music_device == MUSIC_SID && psid_driver() && gamedisk_entries > GAMEDISK_C64_SOUNDS) {
    gamedisk_entry_t e;
    gamedisk_entry(GAMEDISK_C64_SOUNDS, &e);
    if (e.disk && e.length <= (uint16_t)SID_BLOCKS * 0x2000u &&
        gamedisk_load(GAMEDISK_C64_SOUNDS, BLK_SOUND_AREA, 0) == GAMEDISK_OK) {
      psid_blob_block = BLK_SOUND_AREA;
      psid_init();
      sid_on = 1;
      sound_music_device = sound_music_alt;   /* (the rest: as without) */
    }
    diskio_motor_used();
  }
#endif
#if defined(SCUMM_V3) && defined(SCUMM_V3_NATIVE_LFL)
  v3_driver();                           /* from the boot disk, while it is in */
#endif
  sound_coco_ready = 1;
}

/* From the 60 Hz interrupt: the player's work for this frame. */
void sound_coco_tick(void)
{
  if (sid_on) {
    psid_tick();
  }
  sound_refill();
}

#if defined(GAME_LOOM) || defined(GAME_INDY3)
static uint8_t fx_res;                   /* the PCjr effect playing: its l_id */
#endif

static uint8_t protected(uint8_t i)
{
#if defined(GAME_LOOM) || defined(GAME_INDY3)
  if (pcjr_fx_on && l_id[i] == fx_res) {
    return 1;
  }
#endif
  return (l_id[i] == effect_id && sound_state) || (l_id[i] == MUSIC_CACHED() && sound_music_on);
}

/* A free run of n blocks at or after `from`, pushing out what's there
 * unless it is playing; 0xFF if there is none. */
static uint8_t place(uint8_t n)
{
  uint8_t k, i, start, lo = sid_on ? SID_BLOCKS : 0;
  for (k = 0; k < BLK_SOUND_COUNT; ++k) {
    uint8_t ok = 1;
    start = (uint8_t)((l_next + k) % BLK_SOUND_COUNT);
    if (start < lo || start + n > BLK_SOUND_COUNT) {
      continue;
    }
    for (i = 0; i < LOADED_MAX; ++i) {
      if (l_id[i] != SOUND_NONE && protected(i) &&
          l_blk[i] < start + n && l_blk[i] + l_n[i] > start) {
        ok = 0;
      }
    }
    if (ok) {
      for (i = 0; i < LOADED_MAX; ++i) {
        if (l_id[i] != SOUND_NONE && l_blk[i] < start + n && l_blk[i] + l_n[i] > start) {
          l_id[i] = SOUND_NONE;
        }
      }
      l_next = (uint8_t)((start + n) % BLK_SOUND_COUNT);
      return start;
    }
  }
  return 0xFF;
}

#if defined(SCUMM_V3) && defined(SCUMM_V3_NATIVE_LFL)
/* (native: v3_play loads the music itself, from the LFL files) */
static uint8_t provide(uint8_t id)
{
  (void)id;
  return 0;
}
#elif defined(SCUMM_V3)
/* The first block of directory entry `entry`, cached as `id`, loading it if
 * need be; 0 if it can't be. */
static uint8_t provide_entry(uint8_t id, uint16_t entry)
{
  gamedisk_entry_t e;
  uint8_t i, i2, n, at;
  for (i = 0; i < LOADED_MAX; ++i) {
    if (l_id[i] == id) {
      return (uint8_t)(BLK_SOUND_AREA + l_blk[i]);
    }
  }
  if (entry >= gamedisk_entries) {
    return 0;
  }
  gamedisk_entry(entry, &e);
  if (!e.disk || (gamedisk_current && e.disk != gamedisk_current)) {
    return 0;                            /* none, or not on this disk */
  }
  n = (uint8_t)((e.length + 0x1FFF) >> 13);
  if (n == 0 || n > BLK_SOUND_COUNT) {
    return 0;
  }
  at = place(n);
  if (at == 0xFF) {
    return 0;
  }
  for (i = 0; i < LOADED_MAX && l_id[i] != SOUND_NONE; ++i) {
  }
  if (i == LOADED_MAX) {
    i = 0;                               /* (not reached: at most 6 blocks) */
  }
  for (i2 = 0; i2 < n; ++i2) {           /* the resource cache's pages there go */
    diskio_cache_drop_block((uint8_t)(BLK_SOUND_AREA + at + i2));
  }
  if (gamedisk_load(entry, (uint8_t)(BLK_SOUND_AREA + at), 0) != GAMEDISK_OK) {
    diskio_motor_used();
    return 0;
  }
  diskio_motor_used();
  l_id[i] = id;
  l_blk[i] = at;
  l_n[i] = n;
  return (uint8_t)(BLK_SOUND_AREA + at);
}

/* The first block of sound `id`, loading it if need be; 0 if it can't be. */
static uint8_t provide(uint8_t id)
{
  if (id >= gamedisk_sounds) {
    return 0;
  }
  return provide_entry(id, GAMEDISK_SOUND(id));
}
#else
/* The first block of sound `id`, loading it if need be; 0 if it can't be. */
static uint8_t provide(uint8_t id)
{
  gamedisk_entry_t e;
  uint8_t i, i2, n, at;
  for (i = 0; i < LOADED_MAX; ++i) {
    if (l_id[i] == id) {
      return (uint8_t)(BLK_SOUND_AREA + l_blk[i]);
    }
  }
  if (id >= gamedisk_sounds) {
    return 0;
  }
  gamedisk_entry(GAMEDISK_SOUND(id), &e);
  if (!e.disk || (gamedisk_current && e.disk != gamedisk_current)) {
    return 0;                            /* none, or not on this disk */
  }
  n = (uint8_t)((e.length + 0x1FFF) >> 13);
  if (n == 0 || n > BLK_SOUND_COUNT) {
    return 0;
  }
  at = place(n);
  if (at == 0xFF) {
    return 0;
  }
  for (i = 0; i < LOADED_MAX && l_id[i] != SOUND_NONE; ++i) {
  }
  if (i == LOADED_MAX) {
    i = 0;                               /* (not reached: at most 6 blocks) */
  }
  for (i2 = 0; i2 < n; ++i2) {           /* the resource cache's pages there go */
    diskio_cache_drop_block((uint8_t)(BLK_SOUND_AREA + at + i2));
  }
  if (gamedisk_load(GAMEDISK_SOUND(id), (uint8_t)(BLK_SOUND_AREA + at), 0) != GAMEDISK_OK) {
    diskio_motor_used();
    return 0;
  }
  diskio_motor_used();
  l_id[i] = id;
  l_blk[i] = at;
  l_n[i] = n;
  return (uint8_t)(BLK_SOUND_AREA + at);
}
#endif

#ifdef SCUMM_V3
/* Loom with an MT-32: the Roland set is all of its sound (its scripts ask
 * for the Roland numbers), so nothing else plays: a sound without an MT-32
 * version stays silent rather than going to AdLib, PCjr or anything. */
#if defined(GAME_LOOM) || defined(GAME_INDY3)
#define LOOM_MT32_ONLY(set) (set)
#else
#define LOOM_MT32_ONLY(set) 0
#endif

/* The v3 games' music: an MT-32 (MIDI Maestro) or AdLib (SuperSprite FM+)
 * version of sound `id`, from its own directory entry (after the sounds and
 * the entry after them: the AdLib set, then the MT-32 set, one entry per
 * sound). Only the version for the hardware found is ever loaded. 1 if it
 * plays; 0 (no such hardware or version) for the sound's other versions. */
/* The one driver for it (DRV entries after the two sets: AdLib, then
 * MT-32), loaded the first time into block $3E past the object table, where
 * sound_asm.asm's stubs call it. An MT-32 wins over an FM+ if both are
 * there; a driver that won't load leaves its hardware unused. */
static uint8_t v3_drv;                  /* 0 not yet, 1 loaded, 2 none */
static void v3_driver(void)
{
  uint8_t k;
  if (v3_drv) {
    return;
  }
  v3_drv = 2;
#if !defined(GAME_LOOM) && !defined(GAME_INDY3)
  sound_midi = 0;                       /* (only Loom and Indy 3 have MT-32 music) */
#endif
  if (sound_midi) {
    sound_fm_here = 0;                  /* (MT-32 first: AdLib never loaded) */
  }
  if (!sound_midi && !sound_fm_here) {
    return;
  }
  k = sound_midi ? 1 : 0;
#ifdef SCUMM_V3_NATIVE_LFL
  if (!sound_midi && sound_opl) {
    k = 2;                              /* (the OPL before the FM+) */
  }
  if (gamedisk_load((uint16_t)(1 + k), 0x3E, 0x1000) != GAMEDISK_OK) {   /* boot disk entries 1-3 */
#else
  if (gamedisk_load(GAMEDISK_SOUND(gamedisk_sounds + 1 + 2 * gamedisk_sounds + k),
                    0x3E, 0x1000) != GAMEDISK_OK) {
#endif
    sound_midi = sound_fm_here = 0;
    return;
  }
  v3_drv = 1;
  v3_drv_init();
}

#ifdef SCUMM_V3_NATIVE_LFL
/* Native: the sound's resource straight from the game's own LFL files. An
 * MT-32 plays Loom's Roland sounds (size u16, 2 bytes, C8 00, the track,
 * which the player takes from the 00 before it); an FM+ the AdLib block
 * (the driver converts it as it starts, adlib_native). */
#if defined(GAME_LOOM) || defined(GAME_INDY3)
/* A sound with no music version is an effect: its PCjr resource (the block
 * the LFL starts with), played by pcjr_player.asm on the GMC or SSC. Loom
 * plays its PCjr sounds only with neither an MT-32 nor an AdLib (its scripts
 * then ask for them as for a PCjr); Indy 3's effects always. */
static uint8_t v3_fx(uint8_t id, uint8_t blk, uint8_t old)
{
#ifdef GAME_LOOM
  if (sound_midi || sound_fm_here) {
    return old;
  }
#endif
  if (pcjr_effect(id, blk, v3_native_priority(blk), 0, 0)) {
    effect_id = id;
    fx_res = (uint8_t)(0x80 | id);
  }
  return 1;
}
#define V3_FX(id, blk, old) v3_fx(id, blk, old)
#else
#define V3_FX(id, blk, old) (old)
#endif
static uint8_t v3_play(uint8_t id)
{
  uint8_t blk, i, i2, n, at;
  uint16_t len;
  if (!v3_drv) {
    v3_driver();
  }
  if (!(sound_midi || sound_fm_here || pj_ok) || id >= 0x7F) {
    return 0;
  }
  for (i = 0; i < LOADED_MAX && l_id[i] != (uint8_t)(0x80 | id); ++i) {
  }
  if (i < LOADED_MAX) {
    blk = (uint8_t)(BLK_SOUND_AREA + l_blk[i]);
  }
  else {
    at = place(BLK_SOUND_COUNT);
    if (at == 0xFF) {
      return 1;
    }
    for (i = 0; i < LOADED_MAX && l_id[i] != SOUND_NONE; ++i) {
    }
    if (i == LOADED_MAX) {
      i = 0;
    }
    for (i2 = 0; i2 < BLK_SOUND_COUNT; ++i2) {
      diskio_cache_drop_block((uint8_t)(BLK_SOUND_AREA + at + i2));
    }
    len = diskio_native_sound(id, (uint8_t)(BLK_SOUND_AREA + at), (uint8_t)(BLK_SOUND_COUNT - at));
    diskio_motor_used();
    if (len < 8) {
      return sound_midi;                 /* (Loom with an MT-32: silent) */
    }
    n = (uint8_t)((len + 0x1FFF) >> 13);
    if (at + n > BLK_SOUND_COUNT) {
      n = (uint8_t)(BLK_SOUND_COUNT - at);   /* (the tail is in SOUND_SPILL) */
    }
    l_id[i] = (uint8_t)(0x80 | id);
    l_blk[i] = at;
    l_n[i] = n;
    blk = (uint8_t)(BLK_SOUND_AREA + at);
  }
#if defined(GAME_LOOM) || defined(GAME_INDY3)
  if (sound_midi) {
    if (!v3_native_roland(blk)) {
      return V3_FX(id, blk, 1);          /* (Loom: silent; Indy 3: an effect) */
    }
    music_hw_stop();
    sound_music_dev = MUSIC_MT32;
    mt32_hw_start(blk, 0, 5);
  }
  else
#endif
  {
    if (!sound_fm_here || !adlib_native_start(blk)) {
      return V3_FX(id, blk, 0);          /* (not music, or no AdLib: the PCjr resource) */
    }
    sound_music_dev = MUSIC_FM;
  }
  music_id = id;
  music_v3 = 1;
  sound_music_id = id;
  return 1;
}
#else
static uint8_t v3_play(uint8_t id)
{
  uint8_t set, blk;
  v3_driver();
  if (sound_midi) {
    set = 1;
  }
  else if (sound_fm_here) {
    set = 0;
  }
  else {
    return 0;
  }
  if (id >= gamedisk_sounds || id >= 0x7F) {
    return LOOM_MT32_ONLY(set);
  }
  blk = provide_entry((uint8_t)(0x80 | id),
                      GAMEDISK_SOUND(gamedisk_sounds + 1 + (set ? gamedisk_sounds : 0) + id));
  if (!blk) {
    return LOOM_MT32_ONLY(set);
  }
  music_hw_stop();
  music_id = id;
  music_v3 = 1;
  sound_music_id = id;
  if (set) {
    sound_music_dev = MUSIC_MT32;
    mt32_hw_start(blk, 0, 0);
  }
  else {
    sound_music_dev = MUSIC_FM;
    adlib_hw_start(blk, 0, 0);
  }
  return 1;
}
#endif
#endif

/* For the resource cache (diskio_coco.c), which uses the sound area's
 * blocks while sounds don't. */
uint8_t sound_coco_block_playing(uint8_t block)
{
  uint8_t i, b = (uint8_t)(block - BLK_SOUND_AREA);
  if (sid_on && b < SID_BLOCKS) {
    return 1;                            /* the C64 sounds: always kept */
  }
  for (i = 0; i < LOADED_MAX; ++i) {
    if (l_id[i] != SOUND_NONE && protected(i) && l_blk[i] <= b && l_blk[i] + l_n[i] > b) {
      return 1;
    }
  }
  return 0;
}

void sound_coco_release_block(uint8_t block)
{
  uint8_t i, b = (uint8_t)(block - BLK_SOUND_AREA);
  for (i = 0; i < LOADED_MAX; ++i) {
    if (l_id[i] != SOUND_NONE && !protected(i) && l_blk[i] <= b && l_blk[i] + l_n[i] > b) {
      l_id[i] = SOUND_NONE;
    }
  }
}

void sound_play(uint8_t sound_id)
{
  uint8_t blk, was_effect;
  if (!sound_coco_ready) {
    return;
  }
  sound_coco_wanted = sound_id;
  if (SID_HAS(sound_id)) {
    psid_start(sound_id);
    return;
  }
#ifdef SCUMM_V3
  if (v3_play(sound_id)) {
    return;                              /* its MT-32 or AdLib version */
  }
#endif
  blk = provide(sound_id);
  if (!blk) {
    return;
  }
  sound_set_bank(blk);
  was_effect = sound_current_id;
  sound_current_id = SOUND_NONE;
  sound_music_id = SOUND_NONE;
  if (snd_is_music(0)) {
    if (sound_music_device == MUSIC_NONE) {
      return;                            /* no FM+ (and the AY is off) */
    }
    snd_play(0);
    if (sound_music_on) {
      music_id = sound_id;
#ifdef SCUMM_V3
      music_v3 = 0;
#endif
    }
    sound_current_id = was_effect;
    return;
  }
  snd_play(0);
  if (sound_current_id == 0) {
    effect_id = sound_id;                /* it started */
    effect_looped = sound_is_looped(0);
  }
  else {
    sound_current_id = was_effect;       /* a more important one plays on */
  }
}

void sound_play_music(uint8_t sound_id)
{
  sound_play(sound_id);
}

void sound_stop(uint8_t sound_id)
{
  if (SID_HAS(sound_id)) {
    psid_stop(sound_id);
    return;
  }
  if (sound_id == effect_id && sound_state) {
    sound_hw_stop();
    effect_id = SOUND_NONE;
  }
#if PCJR_MUSIC
  if (sound_id == effect_id && pcjr_fx_on) {
    pcjr_fx_stop();                      /* a PCjr effect (no DAC sound) */
    effect_id = SOUND_NONE;
  }
#endif
  if (sound_id == music_id && sound_music_on) {
    music_hw_stop();
    music_id = SOUND_NONE;
  }
}

void sound_stop_music(void)
{
  if (sid_on) {
    psid_stop_music();
  }
#ifdef GAME_LOOM
  if (pcjr_fx_on) {                      /* (Loom's PCjr music is a PCjr effect) */
    pcjr_fx_stop();
    effect_id = SOUND_NONE;
  }
#endif
  if (sound_music_on) {
    music_hw_stop();
  }
  music_id = SOUND_NONE;
}

/* A looping effect counts as finished for scripts that wait on it: it
 * plays until stopped, and a script waiting for it would wait forever
 * (Maniac Mansion's intro starts one, sound 56, then waits). */
uint8_t sound_coco_asked;                /* last id a script asked about (tests) */

uint8_t sound_is_playing(uint8_t sound_id)
{
  sound_coco_asked = sound_id;
  if (SID_HAS(sound_id)) {
    return psid_playing(sound_id);
  }
#if PCJR_MUSIC
  if (sound_id == effect_id && pcjr_fx_on) {
    return 1;                            /* a PCjr effect, still playing */
  }
#endif
  return (sound_id == effect_id && sound_state && !effect_looped) ||
         (sound_id == music_id && sound_music_on);
}

void sound_reset(void)
{
  if (sid_on) {
    psid_stop_all();
  }
  sound_hw_stop();
  music_hw_stop();
#if PCJR_MUSIC
  pcjr_fx_stop();
#endif
  effect_id = music_id = SOUND_NONE;
}

void sound_mute_sounds(uint8_t enable_mute)
{
  if (enable_mute) {
    sound_reset();                       /* (pause: the DAC has no mute) */
  }
}

uint8_t sound_is_music_id(uint8_t sound_id)
{
  return sound_id == music_id;
}

void sound_handle_play_triggers(void) {}
void sound_stop_finished_slots(void) {}
