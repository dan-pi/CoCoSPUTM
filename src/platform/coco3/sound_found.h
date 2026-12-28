/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* What probe_ovl.c found, for sound.c (the v3 and v4 games). */
#pragma once
struct sound_found {
  uint8_t fm;                      /* a SuperSprite FM+ */
  uint8_t ssc, ssc_sel;            /* a Speech/Sound Cartridge, and $FF7F for it */
  uint8_t opl, opl_mpi;            /* an OPL2/3, and $FF7F for it (0: as it is) */
  uint8_t gime;                    /* gime_probe's */
};
extern uint8_t gime_found;         /* the same, in every game: 1 PAL, + 2 a 1987 GIME */
