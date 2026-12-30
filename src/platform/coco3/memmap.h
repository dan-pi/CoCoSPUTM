/* CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* 512K memory map
 *
 * The CoCo 3 MMU maps 8K physical blocks ($00-$3F on a 512K machine) into
 * eight 8K CPU slots. At power-on Disk BASIC uses blocks $38-$3F for the
 * 64K CPU view; the engine runs from $39, $3B and $3F and reuses the rest
 * (BASIC's ROM copy and workspace are overwritten once the loader hands
 * over: the engine never returns to BASIC).
 * See the porting plan, "Memory map and banking".
 *
 * Data window (decided 9 Nov 2026): 24K, slots 4-6. The MEGA65 maps its
 * 16K data window at 256-byte granularity, so a mapped resource always
 * starts at $8000; the CoCo 3 maps 8K blocks. The engine therefore maps
 * the three blocks holding the start of a resource and reads its address
 * from res_mapped (see map.h), which keeps MEGASPUTM's guarantee that at
 * least 16K from the start of the resource is visible.
 */

#ifndef SPUTM_MEMMAP_H
#define SPUTM_MEMMAP_H

/* ---- CPU view while the engine runs -------------------------------
 *
 *   slot 0  $0000-$1FFF  low: stack (below $0600), low code (room, fdc,
 *                        input, font), low bss          block $39
 *   slots 1-2 $2000-$5FFF  one of the 16K code banks    blocks $18-$21, $3C-$3D (and 8K bank 5)
 *   slot 3  $6000-$7FFF  fixed code: C runtime, interrupt hook, platform,
 *                        bank thunks; the tightest part block $3B
 *   slots 4-6 $8000-$DFFF  data window (24K): a resource, the near data
 *                        (UNMAP_DS), or a drawing routine's borrowed blocks
 *   slot 7  $E000-$FDFF  data: VM state, globals      block $3F
 *                        ($FE00-$FEFF vectors, $FF00 up I/O)
 *
 * (The test programs m0-m9 are single images at $4000 and use the same
 * physical blocks for screens, room and heap.) */
#define SLOT_RUNTIME     0
#define SLOT_CODE_WINDOW 1  /* banks: slots 1-2 */
#define SLOT_MAIN_LO     2
#define SLOT_MAIN_HI     3  /* fixed code */
#define SLOT_DATA0       4
#define SLOT_DATA1       5
#define SLOT_DATA2       6
#define SLOT_TOP         7

#define CODE_WINDOW_ADDR 0x2000
#define DATA_WINDOW_ADDR 0x8000
#define DATA_WINDOW_SIZE 0x6000   /* 24K */

/* Resources the disk cache can track at once (diskio_coco.c), 5 bytes
 * each. More of them matter with RAM past 512K, where pages are plentiful. */
#define CACHE_SLOTS  128

/* ---- Physical blocks (512K = $00-$3F) ---------------------------------
 * Sizes checked 9 Nov 2026 against both games:                        */
#define BLK_SCREEN_A     0x00  /* 7 blocks: 200 rows of 256 bytes (51,200): */
                               /*   the GIME's 512-pixel virtual line, so  */
                               /*   rooms scroll by its horizontal offset  */
#define BLK_SCREEN_B     0x07  /* 7 blocks (double buffering)                */
#define SCREEN_BLOCKS    7
#define BLK_VIEW_MASK    0x06  /* the view mask, 5,120 bytes from $0800 in   */
#define VIEW_MASK_OFF    0x0800 /*  screen A's last block (past its $C800)   */
/* Loom's and Indy 3's code bank 5 (the text in their own fonts:
 * script_v3_font.c) is the 6K past the picture in a screen's last block,
 * linked at $2800 (the Makefile's BANK5_AT): screen B's for Loom, whose
 * picture verbs have screen A's; screen A's for Indy 3, whose decoded objects
 * have B's (v3_objcache.c). */
#define BLK_ROOM_BITMAP  0x0E  /* 8 blocks: widest room 960 px = 61,440      */
#define BLK_ROOM_MASK    0x16  /* 2 blocks: 960 px = 15,360                  */
#define BLK_OBJECT_CACHE 0x2A  /* 3 blocks: composite, 20,480                */
#define BLK_ACTOR_WORK   0x2D  /* 2 blocks: actor canvases (16K), nothing    */
                               /*   else                                     */
/* Loom: one canvas of up to 6.5K more, past the full-height room mask (48
 * strips of 200 bytes from $2A): its swan is a head of 6.5K and a neck of
 * 12K, a byte a pixel */
#define BLK_SPARE_CANVAS   0x2B
#define SPARE_CANVAS_AT    0x0600u
#define SPARE_CANVAS_BYTES 0x1A00u
#define BLK_MODULES      0x18  /* 10 blocks: five 16K code banks; bank 4    */
                               /*   ($20-$21) is the sound player            */
#define BLK_SOUND_CODE   0x20
#define BLK_HEAP_FIRST   0x22  /* resource heap: 8 blocks, 64K ($22-$29);    */
#define BLK_HEAP_COUNT   8     /*   resource.c indexes it by 256-byte page   */
                               /*   in a uint8_t, as MEGASPUTM does          */
/* resource cache: $37 and $3C-$3E (32K, diskio_coco.c); the blocks it
 * had at $2A-$2E went to the wider screens */
#define BLK_SOUND_AREA   0x2F  /* $2F-$34 (48K): sounds loaded to play       */
#if defined(GAME_LOOM)
/* Loom's $2F-$36:
 *   $2F-$34  shared by sounds, from the bottom (all but $34), and the
 *            costumes' own area, from the top (costume_heap.c): the scene in
 *            the elders' chamber shows 82K of room, script and costumes at
 *            once, and a draft cast in the pasture (whose room is 43K) two
 *            costumes of 17K each. Whatever isn't in use makes way
 *   $35      the costumes' too: healing Rusty in the graveyard shows three
 *            of 16K each. (The inventory heap in the other games: Loom's
 *            scripts never pick anything up)
 *   $36      the AdLib effects' or PCjr player, and the fonts past it */
#define BLK_SOUND_COUNT  5
#define SOUND_OWN_BLOCKS 2             /* (where sounds go first) */
#define BLK_COSTUME_AREA BLK_SOUND_AREA
#define COSTUME_AREA_PAGES 224
#define COSTUME_PAGE_FIRST ((BLK_COSTUME_AREA - BLK_HEAP_FIRST) * 32u)
#elif defined(GAME_MONKEY)
/* Monkey Island and the Passport sampler share one map of $2F-$34:
 *   $2F-$30  sounds (PCjr tracks only; the longest, 11.5K, takes both blocks,
 *            so an effect asked for while it plays is not heard)
 *   $31-$33  the costumes' own 24K (costume_heap.c): Monkey Island's pirate
 *            leaders are two costumes of 39 pages beside Guybrush's 38, and a
 *            scene of the sampler's Loom shows 70K at once
 * and code bank 5 (saved games and their menu, and the sampler's picture verbs)
 * is in $36, half of the inventory's 16K: the sampler's few objects don't need
 * it, and all that Monkey Island's player ever picks up is 13.5K, over the
 * whole game. Banks are two blocks, so $37 is mapped at $4000 while it runs:
 * its code and data must fit in 8K (the Makefile checks)
 *   $34      the AdLib effects' or the PCjr player, with variables 256-799
 *            past it
 *   $2B      from $0600, past the full-height room mask: the music driver
 *            (AdLib, OPL or MT-32), and at its end an AdLib effect as loaded
 *            (sfx_ovl.c copies it: the longest is 141 bytes) */
#define BLK_SOUND_COUNT  2
/* Both tracks over 8K (11,565 in the game, 8,200 in the sampler) end below
 * this in the second block, so an effect can be loaded past them there: every
 * other track is under 4K */
#define SOUND_TAIL       0x1000u
#ifdef GAME_PASS
#define BLK_COSTUME_AREA 0x31  /* 3 blocks */
#define COSTUME_AREA_PAGES 96
#else
/* Monkey Island's have $30 as well, last of all and while no sound plays there:
 * Stan's 63 pages and Guybrush's 38, beside a room of 155 and Stan's talk of
 * 64. (COSTUME_SHARED: how many pages that is.) */
#define BLK_COSTUME_AREA 0x30
#define COSTUME_AREA_PAGES 128
#define COSTUME_SHARED   32
#endif
/* its pages follow on from the heap's, as map_ds_heap_page counts them */
#define COSTUME_PAGE_FIRST ((BLK_COSTUME_AREA - BLK_HEAP_FIRST) * 32u)
#define BLK_V4_VARS      (BLK_SOUND_AREA + 5)  /* $34: variables 256-799 */
#define V4_VARS_AT       0x1800u               /* (DRV_PCJR.BIN, DRV_SFX.BIN end below) */
#ifdef GAME_PASS
#define V4_NAMES_SIZE    256
#define BLK_V4_NAMES     BLK_V4_VARS
#define V4_NAMES_AT      (V4_VARS_AT + (V4_NUM_VARS - 256) * 2)
#else
#define V4_NAMES_SIZE    960
#define BLK_V4_NAMES     BLK_NEAR_DATA         /* $35: top of inventory heap */
#define V4_NAMES_AT      (0x2000u - V4_NAMES_SIZE)
#endif
#define SFX_LOAD_AT      0x1E00u               /* in BLK_MUSIC_DRV */
#define SFX_LOAD_MAX     0x0200u
#elif defined(GAME_INDY3)
/* $2F-$31  sounds (the longest is under 8K; each has a block: a loop, the
 *          click of a switch and another)
 * $32-$33  the costumes' own 16K (costume_heap.c): the Grail temple is a room
 *          of 30K, with five people in it whose costumes are 32K
 * $34      the AdLib effects' or PCjr player */
#define BLK_SOUND_COUNT  3
#define BLK_COSTUME_AREA 0x32
#define COSTUME_AREA_PAGES 64
#define COSTUME_PAGE_FIRST ((BLK_COSTUME_AREA - BLK_HEAP_FIRST) * 32u)
#elif defined(SCUMM_V3)
#define BLK_SOUND_COUNT  6     /*   (sound_coco.c); the largest is 38K       */
#else
#define BLK_SOUND_COUNT  5     /* v2: the 6th block ($34) holds the PCjr     */
#define BLK_PCJR_DRV     (BLK_SOUND_AREA + 5)  /* player (DRV_PCJR.BIN, in slot 4) */
#endif
#ifdef GAME_LOOM
#define BLK_SFX_DRV      0x36
#define BLK_PCJR_DRV     0x36
#else
#define BLK_SFX_DRV      (BLK_SOUND_AREA + 5)  /* DRV_SFX.BIN, or */
#endif
#if defined(GAME_INDY3) || defined(GAME_MONKEY)
#define BLK_PCJR_DRV     (BLK_SOUND_AREA + 5)  /* DRV_PCJR.BIN (no FM) */
#endif
#define V4_NUM_VARS      800   /* the game's; the first 256 are in vm_state */
/* v3: a sound may run past the sound area into the first SOUND_SPILL bytes
 * of $35 (heap_coco.h keeps the inventory heap off them) */
#define SOUND_SPILL      0x600u
#define BLK_NEAR_DATA    0x35  /* 3 blocks: what UNMAP_DS maps at $8000;     */
                               /*   the inventory heap is its first 16K      */
                               /*   (heap_coco.c); $37 is resource cache     */
#define BLK_DISK_DIR     0x38  /* game disk directory (gamedisk.c)           */
#define BLK_ENGINE_LOW   0x39  /* slot 0 while the engine runs               */
#define BLK_DISK_SCRATCH 0x3A  /* raw sector scratch (the loader's block     */
                               /*   until it hands over)                     */
#define BLK_ENGINE_FIXED 0x3B  /* slot 3                                     */
#define BLK_FREE_FIRST   0x3C  /* $3C-$3E (24K): resource cache; Disk BASIC's */
                               /*   blocks, reused once the loader is done   */
#define BLK_FREE_COUNT   3
#ifdef SCUMM_V3
#define BLK_V3_CODE      0x3C  /* bank 6: navigation/auxiliaries; no cache in $3C-$3D */
#define BLK_V3_OBJECTS   0x3E  /* (v3 builds) the object table (objects_v3.c), */
#endif                         /*   out of the resource cache (no xSID there) */
/* V3_FONTS, the game's fonts (the Makefile's FONT_BLOCK and FONT_AT, given to
 * v3_font.asm). Monkey Island and the sampler: $3E, past the object table's
 * 4,000 bytes to its end; so their music driver is in $2B. Loom and Indy 3: $34, past the AdLib effects' or the
 * PCjr player, as their music drivers are in $3E from $1000 on. */
#ifdef GAME_MONKEY
#define BLK_MUSIC_DRV    0x2B
#define MUSIC_DRV_AT     0x0600u
#else
#define BLK_MUSIC_DRV    0x3E
#define MUSIC_DRV_AT     0x1000u
#endif
#define BLK_ENGINE_DATA  0x3F  /* slot 7                                     */

/* One-block code modules: only the M2 mapping test (m2/m2_map_test.c) still
 * uses these (map.h without SPUTM_BANKLINK); the engine has four 16K banks. */
#define BLK_MOD_SCRIPT     (BLK_MODULES + 0)
#define BLK_MOD_MAIN_PRIV  (BLK_MODULES + 1)
#define BLK_MOD_DISKIO     (BLK_MODULES + 2)
#define BLK_MOD_GFX        (BLK_MODULES + 3)
#define BLK_MOD_GFX2       (BLK_MODULES + 4)
#define BLK_MOD_SOUND      (BLK_MODULES + 5)
#define BLK_MOD_HELPSCREEN (BLK_MODULES + 6)

/* Blocks Disk BASIC leaves in the CPU map at boot (the loader and the test
 * programs start from this map) */
#define BLK_BOOT_SLOT0   0x38
#define BLK_BOOT_SLOT1   0x39
#define BLK_BOOT_SLOT2   0x3A
#define BLK_BOOT_SLOT3   0x3B
#define BLK_BOOT_SLOT4   0x3C
#define BLK_BOOT_SLOT5   0x3D
#define BLK_BOOT_SLOT6   0x3E
#define BLK_BOOT_SLOT7   0x3F

/* ---- Display -------------------------------------------------------- */
#define SCREEN_WIDTH        320
#define SCREEN_HEIGHT       200
#define SCREEN_BYTES_PER_ROW 256  /* 160 shown, from the horizontal offset */

#endif

