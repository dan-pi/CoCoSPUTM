/* CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* the game's sound calls (src/sound.h) on the CoCo's player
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
 * Music and effects play on the cartridge sound_init found (sound.c), and
 * the game is silent without one. The player
 * itself (sound.c, sound_asm.asm) lives in this bank (bank 4) with this
 * file; only its FIRQ handler (sound_firq.asm) and the bytes it reads are
 * in always-mapped memory. The 60 Hz interrupt calls sound_coco_tick.
 */

#include "sound.h"
#include "memmap.h"
#include "gamedisk.h"
#include "sid_player.h"
#include "platform.h"
#include "gime.h"
#include "sound_found.h"
extern uint8_t sound_gmc;                  /* sound.c: slot + 1, 5 an xSID */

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
#ifdef GAME_MONKEY
/* Its Roland upgrade's tunes are sounds 150 on */
#define ROLAND_FIRST 150
/* (its music, but the PCjr's: effects and the PCjr's are $80 | id) */
#define TUNE_CACHED(id) ((uint8_t)((id) < 0x80 ? (id) : (id) - 96))
#define MUSIC_CACHED() TUNE_CACHED(music_id)
#elif defined(SCUMM_V3)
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
#ifdef SCUMM_V4                          /* (no resource cache) */
#define DROP_CACHED(block) (void)(block)
#else
void diskio_cache_drop_block(uint8_t block);
#define DROP_CACHED(block) diskio_cache_drop_block(block)
#endif
uint16_t diskio_native_sound(uint8_t id, uint8_t block, uint8_t max);
#include <string.h>
#include "vm.h"
#ifdef SCUMM_V4
#include "v4_lec.h"
#include "map.h"
#endif
#if defined(GAME_LOOM) || defined(GAME_INDY3) || defined(GAME_MONKEY)
uint8_t v3_native_roland(uint8_t block);
#ifdef GAME_LOOM
uint8_t cost_lend(uint8_t first, uint8_t n);   /* costume_heap.c */
#else
uint8_t cost_lend(uint8_t blocks);       /* costume_heap.c */
#endif
uint8_t v3_native_priority(uint8_t block);
#endif

#ifdef SFX_OVL
/* AdLib effects: sfx_ovl.c in its own block (sound_asm.asm's sfx_call) */
uint8_t sfx_call(uint8_t op, uint8_t arg, uint16_t p);
extern uint8_t sfx_shared[4];
enum { SFX_INIT, SFX_START, SFX_STOP, SFX_PLAYING, SFX_TICK };
static uint8_t sfx_state;                /* 1: loaded, 2: one may be playing */
#endif

#ifdef GAME_MONKEY
#define ROLAND_ENTRY 6                   /* boot disk entries: after the drivers */
#ifdef GAME_PASS
/* The sampler has no Roland music: its tunes' are the full games'
 * (tools/coco3/passroland.py, in this order). The first PASS_NOTES, the
 * notes of Loom's staff, are in one entry, NOTE_BYTES each, kept past the
 * driver. */
#define PASS_NOTES 9
#define NOTE_BYTES 72
#define NOTES_AT   0x1000u
static const char pass_tunes[] = { 1, 2, 3, 4, 5, 6, 7, 8, 10, 13, 23, 25, 58, 69, 114, 116, -126,
                                   -125, -124, -123, -122, -121, -127,
                                   -120, -119, -118, -117 };
/* The last are extra: its Indy 3 has music only for its titles and travels, and
 * its Monkey Island but two short tunes, so with an MT-32 their rooms get the
 * full games' (passroland.py says which; sound_handle_play_triggers): rooms 20
 * to 27, then 51 to 58 (not the kitchen, 51: getting the fish is a matter of
 * timing, and the music takes some of the machine's). 129 is the pirate's "LeChuck.": its effect, and
 * LeChuck's theme. */
#define PASS_EXTRA 131
#define PASS_DOCK  55
static const char pass_room_tune[] = {
  -119, -118, -119, -119, -119, -120, 0, -117,
  0, -125, -124, -123, -121, -123, -122, -125 };
static uint8_t last_tune = SOUND_NONE;   /* the last to start */
#endif
#endif

#ifdef SCUMM_V3
static void v3_driver(void);
#endif

#if SPLIT_SCROLL
extern uint8_t split_lag, split_blank;  /* sound_firq.asm */
#endif

void sound_coco_init(void)
{
  memset(l_id, SOUND_NONE, LOADED_MAX);
  snd_init(BLK_SOUND_AREA);              /* finds the sound hardware, and which GIME */
  if (gime_found & 1) {
    video_50hz = 1;
    GIME_VMODE = VMODE_GRAPHICS | 0x08;
#if SPLIT_SCROLL
    split_blank += 50;
#endif
  }
#if SPLIT_SCROLL
  if (gime_found & 2) {
    --split_lag;
    ++split_blank;
  }
#endif
#if XSID
  if (sound_music_device == MUSIC_SID && psid_driver() && gamedisk_entries > GAMEDISK_C64_SOUNDS) {
    gamedisk_entry_t e;
    gamedisk_entry(GAMEDISK_C64_SOUNDS, &e);
    if (e.disk && e.length <= (uint16_t)SID_BLOCKS * 0x2000u &&
        gamedisk_load(GAMEDISK_C64_SOUNDS, BLK_SOUND_AREA, 0) == GAMEDISK_OK) {
      psid_blob_block = BLK_SOUND_AREA;
      psid_init();
      sid_on = 1;
      if (sound_gmc == 5) {              /* (it isn't the PCjr's too) */
        sound_gmc = 0;
        pj_ok = sound_music_alt == MUSIC_SSC;
      }
    }
    diskio_motor_used();
  }
  if (sound_music_device == MUSIC_SID) {
    sound_music_device = sound_music_alt;     /* (the rest: as without. No C64 disks: the
                                               * PCjr's sound is the SID's, sound_gmc 5) */
  }
#endif
#ifdef SCUMM_V3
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
#ifdef SFX_OVL
  if (sfx_state == 2 && !sfx_call(SFX_TICK, 0, 0)) {
    sfx_state = 1;
  }
#endif
}

#if defined(GAME_LOOM) || defined(GAME_INDY3) || defined(GAME_MONKEY)
static uint8_t fx_res;                   /* the PCjr effect playing: its l_id */
#endif

static uint8_t protected(uint8_t i)
{
#if defined(GAME_LOOM) || defined(GAME_INDY3) || defined(GAME_MONKEY)
  if (pcjr_fx_on && l_id[i] == fx_res) {
    return 1;
  }
#elif PCJR_MUSIC && !defined(SCUMM_V3)
  if (pcjr_fx_on && l_id[i] == effect_id) {
    return 1;
  }
#endif
  return l_id[i] == MUSIC_CACHED() && sound_music_on;
}

/* A free run of n blocks at or after `from`, pushing out what's there
 * unless it is playing; 0xFF if there is none. */
static uint8_t place(uint8_t n)
{
  uint8_t k, i, start, lo = sid_on ? SID_BLOCKS : 0;
  for (k = 0; k < BLK_SOUND_COUNT; ++k) {
    uint8_t ok = 1;
#ifdef GAME_LOOM
    /* its own blocks first: the rest are the costumes' (memmap.h) */
    start = k < SOUND_OWN_BLOCKS ? (uint8_t)((l_next + k) & 1) : k;
#else
    start = (uint8_t)((l_next + k) % BLK_SOUND_COUNT);
#endif
    if (start < lo || start + n > BLK_SOUND_COUNT) {
      continue;
    }
    for (i = 0; i < LOADED_MAX; ++i) {
      if (l_id[i] != SOUND_NONE && protected(i) &&
          l_blk[i] < start + n && l_blk[i] + l_n[i] > start) {
        ok = 0;
      }
    }
#ifdef GAME_LOOM
    if (ok) {
      ok = cost_lend(start, n);
    }
#elif defined(GAME_MONKEY) && !defined(GAME_PASS)
    if (ok && start + n > 1) {           /* (the second is the costumes' too) */
      ok = cost_lend(1);
    }
#endif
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

#ifndef SCUMM_V3                        /* (v3_play loads its own) */
/* The first block of sound `id`, loading it if need be; 0 if it can't be. */
static uint8_t provide(uint8_t id)
{
  gamedisk_entry_t e;
  uint8_t i, i2, n, at;
#if PCJR_MUSIC
  /* nothing to play it on (no FM+, SSC or GMC): leave it on the disk */
  if (sound_music_device == MUSIC_NONE && !pj_ok) {
    return 0;
  }
#endif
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
    DROP_CACHED((uint8_t)(BLK_SOUND_AREA + at + i2));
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
/* The v3 games' music: an MT-32 (MIDI Maestro) or AdLib (SuperSprite FM+)
 * version of sound `id`, from its own directory entry (after the sounds and
 * the entry after them: the AdLib set, then the MT-32 set, one entry per
 * sound). Only the version for the hardware found is ever loaded. 1 if it
 * plays; 0 (no such hardware or version) for the sound's other versions. */
/* The one driver for it (DRV entries after the two sets: AdLib, then
 * MT-32), loaded the first time into its place (memmap.h: BLK_MUSIC_DRV), where
 * sound_asm.asm's stubs call it. An MT-32 wins over an FM+ if both are
 * there (the FM+ keeps the effects, but in Loom); a driver that won't load leaves its hardware unused. */
static uint8_t v3_drv;                  /* 0 not yet, 1 loaded, 2 none */
static void v3_driver(void)
{
  uint8_t k;
#ifdef GAME_LOOM
  if (sound_midi) {
    sound_fm_here = 0;                  /* (its upgrade has the effects too) */
  }
#endif
  if (!sound_midi && !sound_fm_here) {
    return;
  }
  k = sound_midi ? 1 : 0;
  if (!sound_midi && sound_opl) {
    k = 2;                              /* (the OPL before the FM+) */
  }
  if (gamedisk_load((uint16_t)(1 + k), BLK_MUSIC_DRV, MUSIC_DRV_AT) != GAMEDISK_OK) {   /* boot disk entries 1-3 */
    sound_midi = sound_fm_here = 0;
    return;
  }
  v3_drv_init();
#ifdef GAME_PASS
  if (sound_midi) {
    gamedisk_load(ROLAND_ENTRY, BLK_MUSIC_DRV, NOTES_AT);
  }
#endif
#ifdef SFX_OVL
  /* the AdLib effects: beside an MT-32's music too, if there's an FM chip */
  if (sound_fm_here &&
      gamedisk_load(4, BLK_SFX_DRV, 0) == GAMEDISK_OK) {   /* boot disk entry 4 */
    sfx_call(SFX_INIT, (uint8_t)(!sound_opl + (sound_midi << 1)), (uint16_t)sfx_shared);
    sfx_state = 1;
  }
#endif
}

/* The sound's resource straight from the game's own LFL files. An
 * MT-32 plays Loom's Roland sounds (size u16, 2 bytes, C8 00, the track,
 * which the player takes from the 00 before it); an FM+ the AdLib block
 * (the driver converts it as it starts, adlib_native). */
#if defined(GAME_LOOM) || defined(GAME_INDY3) || defined(GAME_MONKEY)
/* A sound with no music version is an effect: its PCjr resource (the block
 * the LFL starts with), played by pcjr_player.asm on the GMC or SSC. Loom
 * plays its PCjr sounds only with neither an MT-32 nor an AdLib (its scripts
 * then ask for them as for a PCjr); Indy 3's effects always. */
static uint8_t v3_fx(uint8_t id, uint8_t blk, uint8_t old)
{
#if defined(SFX_OVL) && !defined(GAME_MONKEY)   /* (adlib_play) */
  if (sfx_state && sfx_call(SFX_START, id, blk)) {
    sfx_state = 2;
    return 1;                            /* its AdLib effect */
  }
#endif
#ifdef GAME_LOOM
  if (sound_midi || sound_fm_here) {
    return old;
  }
#elif defined(GAME_INDY3)
  if (sound_fm_here) {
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
#ifdef SCUMM_V3
static void tune_started(uint8_t id, uint8_t dev)
{
  sound_music_dev = dev;
#ifdef GAME_PASS
  last_tune = id;
#endif
  music_id = id;
  sound_music_id = id;
}
#endif

#ifdef GAME_MONKEY
static uint8_t tail_used;                /* the tune goes past SOUND_TAIL */

static uint8_t tune_loaded;              /* tune_place's: it is there already */

/* Blocks for a tune of `length`, the music stopped: the first, 0 if there are
 * none. Two of Monkey Island's are over 16K (its title's, 23K for an MT-32,
 * 21K for an AdLib): they go on into the costumes' memory (memmap.h). */
static uint8_t tune_place(uint8_t id, uint16_t length)
{
  uint8_t i, n = (uint8_t)((length + 0x1FFF) >> 13), at;
  music_hw_stop();
  music_id = SOUND_NONE;
  tune_loaded = 0;
  tail_used = length > 0x2000u + SOUND_TAIL;
  id = TUNE_CACHED(id);
  for (i = 0; i < LOADED_MAX; ++i) {
    if (l_id[i] == id && n < 3) {
      tune_loaded = 1;
      return (uint8_t)(BLK_SOUND_AREA + l_blk[i]);
    }
  }
#ifndef GAME_PASS
  if (n > BLK_SOUND_COUNT && !cost_lend(2)) {
    return 0;
  }
#endif
  if (n > 1) {
    pcjr_fx_stop();
    effect_id = SOUND_NONE;
  }
  at = place(n > BLK_SOUND_COUNT ? BLK_SOUND_COUNT : n);
  if (at == 0xFF) {
    return 0;
  }
  for (i = 0; l_id[i] != SOUND_NONE; ++i) {
  }
  l_id[i] = id;
  l_blk[i] = at;
  l_n[i] = n;
  return (uint8_t)(BLK_SOUND_AREA + at);
}

/* that tune didn't load */
static void sound_coco_forget(uint8_t blk)
{
  uint8_t i;
  for (i = 0; i < LOADED_MAX; ++i) {
    if (l_blk[i] == (uint8_t)(blk - BLK_SOUND_AREA)) {
      l_id[i] = SOUND_NONE;
    }
  }
}


/* A Roland tune, from the boot disk (a 0, which the player skips, then the
 * track: mklfldisks.py). 0: `id` has none. */
static uint8_t roland_play(uint8_t id)
{
  gamedisk_entry_t e;
  uint8_t blk, k;
#ifdef GAME_PASS
  for (k = 0; (uint8_t)pass_tunes[k] != id; ++k) {
    if (k == sizeof pass_tunes - 1) {
      return 0;
    }
  }
  if (k < PASS_NOTES) {
    music_hw_stop();
    mt32_hw_start(BLK_MUSIC_DRV, 0, NOTES_AT + (uint16_t)k * NOTE_BYTES);
    tune_started(id, MUSIC_MT32);
    return 1;
  }
  k -= PASS_NOTES - 1;
#else
  if (id < ROLAND_FIRST) {
    return 0;
  }
  k = (uint8_t)(id - ROLAND_FIRST);
#endif
  if (k >= gamedisk_sounds) {
    return 1;
  }
  k += ROLAND_ENTRY;
  gamedisk_entry(k, &e);
  blk = tune_place(id, e.length);
  if (!blk) {
    return 1;
  }
  if (!tune_loaded) {
    if (gamedisk_load(k, blk, 0) != GAMEDISK_OK) {
      sound_coco_forget(blk);
      return 1;
    }
    diskio_motor_used();
  }
#ifdef GAME_PASS
  if (tune_loaded && id == last_tune && id >= PASS_EXTRA) {
    mt32_resume();                       /* the same room's music, or the next's */
  }
  else
#endif
  mt32_hw_start(blk, 0, 0);
  tune_started(id, MUSIC_MT32);
  return id != 129;                      /* (that one is an effect as well) */
}

/* The game's own AdLib version: an effect, or (without an MT-32) a tune. The
 * block's first word, half of its size, is made what the driver skips to come
 * to the block as Loom's and Indy 3's have it (adlib_native). */
static void adlib_play(uint8_t id)
{
  uint8_t blk, saved;
  uint16_t length;
  if (sfx_state && sfx_call(SFX_START, id, 0)) {
sfx_on:
    sfx_state = 2;
    return;
  }
  length = diskio_native_sound(id, 0, V4_ADLIB);
  if (!(length & V4_ADLIB_MUSIC)) {
    diskio_motor_used();
    if (length && sfx_state && sfx_call(SFX_START, id, BLK_MUSIC_DRV)) {
      goto sfx_on;
    }
    return;
  }
  if (sound_midi) {
    return;
  }
  blk = tune_place(id, length & 0x7FFF);
  if (!blk) {
    return;
  }
  if (!tune_loaded) {
    length = diskio_native_sound(id, blk, V4_ADLIB + 1);
    diskio_motor_used();
    if (!length) {
      sound_coco_forget(blk);
      return;
    }
  }
  saved = MAP_MMU(SLOT_DATA0) & 0x3F;
  MAP_MMU(SLOT_DATA0) = blk;
  *(uint16_t *)0x8000 = 0x0200;
  MAP_MMU(SLOT_DATA0) = saved;
  if (adlib_native_start(blk)) {
    tune_started(id, MUSIC_FM);
  }
}
#endif

static uint8_t v3_play(uint8_t id)
{
  uint8_t blk, i, i2, n, at;
#ifdef GAME_LOOM
  uint8_t k;
#endif
  uint16_t len;
#ifdef GAME_MONKEY
  if (sound_midi && roland_play(id)) {
    return 1;
  }
  if (sound_fm_here) {
    adlib_play(id);
    return 1;
  }
#endif
  if (!(sound_midi || sound_fm_here || pj_ok) || id >= 0x7F) {
    return 0;
  }
  for (i = 0; i < LOADED_MAX && l_id[i] != (uint8_t)(0x80 | id); ++i) {
  }
  if (i < LOADED_MAX) {
    blk = (uint8_t)(BLK_SOUND_AREA + l_blk[i]);
  }
  else {
#ifdef GAME_LOOM
    /* The length isn't known yet: two blocks do for nearly all; more would
     * cost costumes their place. One is for an effect beside a tune. */
    static const uint8_t tries[] = { 2, 3, 5, 1 };
    len = 8;
    for (k = 0; ; ++k) {
      if (k == sizeof tries) {
        return len ? 1 : sound_midi;       /* (Loom with an MT-32: silent) */
      }
      n = tries[k];
      if ((at = place(n)) == 0xFF) {
        continue;
      }
      for (i2 = 0; i2 < n; ++i2) {
        if (at + i2 < SOUND_OWN_BLOCKS) DROP_CACHED((uint8_t)(BLK_SOUND_AREA + at + i2));
      }
      len = diskio_native_sound(id, (uint8_t)(BLK_SOUND_AREA + at), n);
      diskio_motor_used();
      if (len >= 8) {
        break;
      }
      len = 0;
    }
    for (i = 0; i < LOADED_MAX && l_id[i] != SOUND_NONE; ++i) {
    }
    if (i == LOADED_MAX) {
      i = 0;
    }
#else
    /* The length isn't known yet, so take the longest run not playing (the
     * music keeps its blocks, and an effect still has room beside it).
     * Indy 3's all fit in one: with more, each pushed the others out, and
     * the biplane's switches were read off the disk at every click. */
#ifdef GAME_INDY3
#define SOUND_TAKES 1
#else
#define SOUND_TAKES BLK_SOUND_COUNT
#endif
    for (n = SOUND_TAKES; (at = place(n)) == 0xFF; ) {
      if (!--n) {
#ifdef GAME_MONKEY
        /* A long tune holds both blocks: the effect goes in the end of the
         * second, past it.  (The player plays one sound, so a higher priority
         * takes over, as with a third block.) */
        if (sound_music_on && tail_used) return 1;
        blk = BLK_SOUND_AREA + 1;
        if (diskio_native_sound(id, blk, 0) >= 8) {
          diskio_motor_used();
          if (pcjr_effect(id, blk, v3_native_priority(blk | 0x80), 0, SOUND_TAIL)) {
            effect_id = id;
            fx_res = (uint8_t)(0x80 | id);
          }
        }
#endif
        return 1;
      }
    }
    for (i = 0; i < LOADED_MAX && l_id[i] != SOUND_NONE; ++i) {
    }
    if (i == LOADED_MAX) {
      i = 0;
    }
    for (i2 = 0; i2 < n; ++i2) {
      DROP_CACHED((uint8_t)(BLK_SOUND_AREA + at + i2));
    }
    len = diskio_native_sound(id, (uint8_t)(BLK_SOUND_AREA + at), n);
    diskio_motor_used();
    if (len < 8) {
      return sound_midi;                 /* (Loom with an MT-32: silent) */
    }
#endif
    n = (uint8_t)((len + 0x1FFF) >> 13);
    if (at + n > BLK_SOUND_COUNT) {
      n = (uint8_t)(BLK_SOUND_COUNT - at);   /* (the tail is in SOUND_SPILL) */
    }
    l_id[i] = (uint8_t)(0x80 | id);
    l_blk[i] = at;
    l_n[i] = n;
    blk = (uint8_t)(BLK_SOUND_AREA + at);
  }
#ifdef GAME_MONKEY
  return v3_fx(id, blk, 0);             /* (the PCjr track is all that is loaded) */
}
#else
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
#endif
#endif

#if defined(GAME_MONKEY) && !defined(GAME_PASS)
/* For the costumes (costume_heap.c): how many blocks what is playing goes up
 * to; and nothing is loaded from `block` on any more */
uint8_t sound_coco_end(void)
{
  uint8_t i, end = 0;
  for (i = 0; i < LOADED_MAX; ++i) {
    if (l_id[i] != SOUND_NONE && protected(i) && l_blk[i] + l_n[i] > end) end = (uint8_t)(l_blk[i] + l_n[i]);
  }
  return end;
}
void sound_coco_forget_from(uint8_t block)
{
  uint8_t i;
  for (i = 0; i < LOADED_MAX; ++i) {
    if (l_blk[i] + l_n[i] > block) l_id[i] = SOUND_NONE;
  }
}
#endif

#ifndef SCUMM_V4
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
#endif

static uint8_t pending_sound, paused_midi;

void sound_play(uint8_t sound_id)
{
#ifndef SCUMM_V3
  uint8_t blk, was_effect;
#endif
#ifndef SCUMM_V3
  if (!sound_coco_ready) {
    return;
  }
#endif
#ifdef GAME_MONKEY
  if (!VAR_DIRECT8(4)) {
    pending_sound = sound_id;
    return;
  }
#endif
  sound_coco_wanted = sound_id;
  if (SID_HAS(sound_id)) {
    psid_start(sound_id);
    return;
  }
#ifdef SCUMM_V3
  v3_play(sound_id);                     /* its MT-32, AdLib or PCjr version */
#else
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
    }
    sound_current_id = was_effect;
    return;
  }
  snd_play(0);
  if (sound_current_id == 0) {
    effect_id = sound_id;                /* it started */
  }
  else {
    sound_current_id = was_effect;       /* a more important one plays on */
  }
#endif
}

void sound_stop(uint8_t sound_id)
{
  if (SID_HAS(sound_id)) {
    psid_stop(sound_id);
    return;
  }
#ifdef SFX_OVL
  if (sfx_state == 2) {
    sfx_call(SFX_STOP, sound_id, 0);
  }
#endif
#if PCJR_MUSIC
  if (sound_id == effect_id && pcjr_fx_on) {
    pcjr_fx_stop();                      /* a PCjr effect */
    effect_id = SOUND_NONE;
  }
#endif
#ifdef GAME_PASS
  if (sound_id >= 0xC0) {                /* off to room sound_id - $C0 */
    if (sound_id > 0xC0 && sound_id < 0xC0 + 20) {
      last_tune = SOUND_NONE;            /* (the menu) */
    }
    if (music_id >= PASS_EXTRA) {
      sound_id = music_id;
    }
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
#if defined(GAME_LOOM) || defined(GAME_MONKEY) || (PCJR_MUSIC && !defined(SCUMM_V3))
  if (pcjr_fx_on) {                      /* (their PCjr music is a PCjr effect) */
    pcjr_fx_stop();
    effect_id = SOUND_NONE;
  }
#endif
  if (sound_music_on) {
    music_hw_stop();
  }
  music_id = SOUND_NONE;
}

/* What a saved game starts again: the music, or the PCjr sound playing (the
 * v4 and the PCjr music are PCjr effects). */
uint8_t sound_coco_playing(void)
{
  if (sound_music_on && music_id != SOUND_NONE) {
    return music_id;
  }
#if PCJR_MUSIC
  if (pcjr_fx_on) {
    return effect_id;
  }
#endif
  return SOUND_NONE;
}

void sound_coco_resume(uint8_t id)
{
  sound_play(id);
}

uint8_t sound_coco_asked;                /* last id a script asked about (tests) */

uint8_t sound_is_playing(uint8_t sound_id)
{
  sound_coco_asked = sound_id;
  if (SID_HAS(sound_id)) {
    return psid_playing(sound_id);
  }
#ifdef SFX_OVL
  if (sfx_state == 2 && sfx_call(SFX_PLAYING, sound_id, 0)) {
    return 1;
  }
#endif
#if PCJR_MUSIC
  /* (music too is a PCjr effect, but the C64's and the Amiga's: scripts wait on it) */
  if (sound_id == effect_id && pcjr_fx_on) {
    return 1;                            /* a PCjr effect, still playing */
  }
#endif
  return sound_id == music_id && sound_music_on;
}

void sound_reset(void)
{
  if (sid_on) {
    psid_stop_all();
  }
#ifdef SFX_OVL
  if (sfx_state == 2) {
    sfx_call(SFX_STOP, 0xFF, 0);
  }
#endif
  music_hw_stop();
#if PCJR_MUSIC
  pcjr_fx_stop();
#endif
  effect_id = music_id = SOUND_NONE;
}

void sound_mute_sounds(uint8_t enable_mute)
{
  if (enable_mute) {
    uint8_t s = sound_coco_playing();
    if (s != SOUND_NONE) {
      pending_sound = s;
#ifdef SCUMM_V3
      paused_midi = sound_midi;
#endif
    }
    sound_reset();                       /* (pause: stop everything) */
  }
}

uint8_t sound_is_music_id(uint8_t sound_id)
{
  return sound_id == music_id;
}

#ifdef GAME_PASS
/* (once a game cycle; it stops as the room is left, before the next is read
 * from the disk: vm.c calls sound_stop with $C0 + the next) */
void sound_handle_play_triggers(void)
{
  uint8_t room = VAR_DIRECT8(4), saved, off;   /* VAR_ROOM_NO */
  if (pending_sound && room) {
    if (paused_midi) {
      mt32_resume();
      tune_started(pending_sound, MUSIC_MT32);
      paused_midi = 0;
    }
    else {
      sound_play(pending_sound);
    }
    pending_sound = 0;
  }
  if (!sound_midi || (sound_music_on && music_id < PASS_EXTRA)) {
    return;
  }
  saved = MAP_MMU(SLOT_DATA0) & 0x3F;    /* variable 257: the game's music is off */
  MAP_MMU(SLOT_DATA0) = BLK_V4_VARS;
  off = ((uint8_t *)0x8000)[V4_VARS_AT + 3];
  MAP_MMU(SLOT_DATA0) = saved;
  if (off) {
    sound_stop(0xC0);
    return;
  }
  room -= 20;
  if (room >= 8) {
    room -= 51 - 20 - 8;
    if (room < 8 || room >= sizeof pass_room_tune) {
      return;
    }
  }
  if (sound_music_on ||
      (room == PASS_DOCK - 51 + 8 && last_tune == SOUND_NONE)) {   /* (its fanfare first) */
    return;
  }
  room = (uint8_t)pass_room_tune[room];
  if (room) {
    roland_play(room);
  }
}
#else
void sound_handle_play_triggers(void)
{
  if (pending_sound && VAR_DIRECT8(4)) {
#ifdef SCUMM_V3
    if (paused_midi) {
      mt32_resume();
      tune_started(pending_sound, MUSIC_MT32);
      paused_midi = 0;
    }
    else
#endif
    sound_play(pending_sound);
    pending_sound = 0;
  }
}
#endif
void sound_stop_finished_slots(void) {}
