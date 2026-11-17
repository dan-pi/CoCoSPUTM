/* SPUTM-CoCo - sound effects through the 6-bit DAC
 *
 * Plays effects from a sound bank built by tools/coco3/gamesound.py: every
 * one of the game's Amiga effects, as recordings at 5,966 Hz or as scripts for
 * one synth voice that changes pitch and volume each tick. One effect at a
 * time; a new effect only interrupts the current one if its SCUMM priority
 * is at least as high, as on the Amiga.
 *
 * The bank sits in physical memory starting at `bank_block`. Playback runs
 * on the GIME timer FIRQ; call sound_refill() (sound_asm.asm) from the
 * 60 Hz interrupt.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef SPUTM_SOUND_H
#define SPUTM_SOUND_H

#include "stdint.h"

/* In the engine the game's own sound calls (src/sound.h: sound_play and so
 * on) are sound_coco.c's; the player's functions go by other names there. */
#ifdef SPUTM_BANKLINK
#define sound_init        snd_init
#define sound_play        snd_play
#define sound_stop        snd_stop
#define sound_stop_all    snd_stop_all
#define sound_is_playing  snd_is_playing
#define sound_available   snd_available
#define sound_is_music    snd_is_music
#endif

#define SOUND_NONE 0xFF

/* Music needs a cartridge: the SuperSprite FM+ (YM2413 FM, preferred when
 * present) or the Tandy Speech/Sound Cartridge (AY-3-8913). sound_init()
 * looks for the SuperSprite and otherwise resets the Speech/Sound
 * Cartridge into direct sound-chip mode. Without either, music ids that
 * have a DAC version (the intros) play on the DAC, mixed in software,
 * which takes most of the CPU while they play; the rest are silent.
 * Effects play either way. Both use $FF7C-$FF7E in their usual
 * setting, so only one can be fitted at a time. */
#ifndef PCJR_MUSIC
#define PCJR_MUSIC 1                /* the DOS versions' PCjr sound (pcjr_player.asm) */
#endif
#ifndef GMC
#define GMC 0                       /* 1: look for a Games Master Cartridge (PCjr sound) */
#endif
#define MUSIC_NONE  0
#define MUSIC_SSC   1               /* Speech/Sound Cartridge, AY-3-8913 */
#define MUSIC_FM    2               /* SuperSprite FM+, YM2413 */
#define MUSIC_SID   3               /* xSID: a SID at XSID_BASE (XSID=1) */
#define MUSIC_GMC   4               /* Games Master Cartridge: SN76489 (PCjr music) */
#define MUSIC_MT32  5               /* (SCUMM_V3) Roland MT-32 on the MIDI Maestro */
#ifndef XSID
#define XSID 0
#endif

extern uint8_t sound_music_device;  /* what sound_init() found or assumed */
extern uint8_t sound_music_alt;     /* with an xSID: the other device found,
                                       for tracks with no SID version */

/* Returns 0 if the bank header is not valid. Builds the volume table, so
 * call it once before playing anything. */
uint8_t sound_init(uint8_t bank_block);

void sound_play(uint8_t id);

/* Play from another bank from now on (the engine loads each sound as a
 * small bank of its own). */
void sound_set_bank(uint8_t bank_block);

/* 1 if the id is an effect that loops until stopped (engine banks only). */
uint8_t sound_is_looped(uint8_t id);
void sound_stop(uint8_t id);
void sound_stop_all(void);
uint8_t sound_is_playing(uint8_t id);

/* 1 if the bank holds an effect or a music track for this id. */
uint8_t sound_available(uint8_t id);

/* 1 if the id is a music track (played on the cartridge). */
uint8_t sound_is_music(uint8_t id);

extern uint8_t sound_current_id;    /* effect playing, SOUND_NONE when silent */
extern uint8_t sound_music_id;      /* music playing, SOUND_NONE when none */

/* sound_asm.asm */
extern uint8_t sound_state;         /* 0 idle, 1 playing, 2 finishing */
extern uint8_t sound_voltab[];      /* 32 volumes x 64 levels */
extern int8_t sound_mixtab[];       /* 32 volumes x 64 levels, signed, for mixing */
extern uint8_t sound_clamptab[];    /* mix sum + 128 -> DAC byte */
extern uint8_t sound_music_on;      /* 1 while a music stream runs */
extern uint8_t sound_music_dev;     /* device of the running stream */
extern uint8_t sound_mux;           /* 0 DAC to the speaker, 1 cartridge */
void sound_hw_start(uint8_t bank_block, uint8_t script_hi, uint16_t script_lo);
void music_hw_start(uint8_t bank_block, uint8_t stream_hi, uint16_t stream_lo);
/* the DOS version's PCjr resource, played on the SSC (pcjr_player.asm) */
void pcjr_hw_start(uint8_t bank_block, uint8_t res_hi, uint16_t res_lo);
/* an effect as its PCjr resource (no DAC sound), beside music on another device */
void pcjr_fx_start(uint8_t bank_block, uint8_t res_hi, uint16_t res_lo);
uint8_t pcjr_effect(uint8_t id, uint8_t blk, uint8_t prio, uint8_t hi, uint16_t lo);
void pcjr_fx_stop(void);
extern uint8_t pcjr_fx_on;          /* a PCjr effect is playing */
uint8_t gmc_detect(void);           /* the GMC's Multi-Pak slot + 1, or 0 */
#ifdef SCUMM_V3
/* the v3 games' AdLib (YM2413) and Roland MT-32 (MIDI Maestro) music */
void adlib_hw_start(uint8_t bank_block, uint8_t res_hi, uint16_t res_lo);
uint8_t adlib_native_start(uint8_t bank_block);   /* the game's own AdLib resource */
void mt32_hw_start(uint8_t bank_block, uint8_t res_hi, uint16_t res_lo);
void v3_drv_init(void);          /* the loaded driver overlay's init */
uint8_t midi_detect(void);          /* a MIDI Maestro's ACIA answers (and is set up) */
extern uint8_t sound_midi;          /* an MT-32 can be played (MIDI Maestro) */
extern uint8_t sound_opl;           /* ... and it is an OPL2/3 on the Multi-Pak (native only) */
extern uint8_t sound_fm_here;       /* AdLib music can be played (SuperSprite FM+) */
#endif
extern uint8_t pj_ok;               /* the PCjr player (DRV_PCJR.BIN in v2) is there to use */
extern uint8_t pj_dev;              /* the PCjr player's output: 0 AY, 1 GMC */
extern uint8_t gmc_slot;
void music_hw_stop(void);
void sound_hw_stop(void);
void sound_refill(void);

#endif

