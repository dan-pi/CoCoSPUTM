/* SPUTM-CoCo - the SCUMM v3 script interpreter's data (script_v3.inc): its
 * own file so the bank linker keeps it in bank 1 with script.c (--bank-bss),
 * out of the fixed and low data windows the v2 engines already fill. Built only for the v3
 * games (GAME=loom, indy3, monkey).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <stdint.h>
#include "vm.h"

#ifdef SCUMM_V4
uint8_t  v3_bitvars[256];                  /* 2,048 bit variables */
#endif
uint16_t v3_locals[NUM_SCRIPT_SLOTS][16];  /* each script's locals */
uint16_t v3_args[16];                      /* a call's arguments */

/* A v3 cutscene runs the game's start/end scripts; it does not apply
 * v2's hard-coded interface freeze or camera restoration. */
uint16_t v3_cutscene_arg[5];
uint16_t v3_cutscene_pc[5];
uint8_t  v3_cutscene_slot[5];
uint8_t  v3_cutscene_depth;
uint8_t  v3_cutscene_caller;               /* slot + 1 while its start script runs */


