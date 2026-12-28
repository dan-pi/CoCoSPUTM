/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Names that scripts have given objects (ScummVM's _newNames). The table is
 * in vm.c's bank (new_names.c): only vm.c may touch it. */
#ifdef GAME_MONKEY
/* Monkey Island renames some 35, up to 32 letters: each is its number, high
 * byte first, its letters and a 0, one after the other, past the variables in
 * block $34 (memmap.h, V4_NAMES_AT); number 0 ends them */
#define NEW_NAME_LEN  33
#else
#ifdef SCUMM_V3           /* Loom and Indy 3 rename at most 11 objects, and   */
#define NEW_NAMES     12  /* and their VM bank is nearly full                   */
#ifdef GAME_LOOM
#undef  NEW_NAMES
#define NEW_NAMES      8  /* (Loom renames 4) */
#endif
#define NEW_NAME_LEN  14
#ifdef GAME_INDY3
#undef  NEW_NAME_LEN
#define NEW_NAME_LEN  18  /* ("money (100 Marks)") */
#endif
#else
#define NEW_NAMES     32
#define NEW_NAME_LEN  20
#endif
typedef struct { uint16_t id; char name[NEW_NAME_LEN]; } new_name_t;
extern new_name_t new_names[NEW_NAMES];
#endif
