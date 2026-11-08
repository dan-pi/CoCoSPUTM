/* SPUTM-CoCo - 512K memory map
 *
 * The CoCo 3 MMU maps 8K physical blocks ($00-$3F on a 512K machine) into
 * eight 8K CPU slots. At power-on Disk BASIC uses blocks $38-$3F for the
 * 64K CPU view; the engine keeps $38, $3A, $3B and $3F there and reuses
 * everything else. See the porting plan, "Memory map and banking".
 *
 * Data window (decided 9 Nov 2026): 24K, slots 4-6. The MEGA65 maps its
 * 16K data window at 256-byte granularity, so a mapped resource always
 * starts at $8000; the CoCo 3 maps 8K blocks. The engine therefore maps
 * the three blocks holding the start of a resource and reads its address
 * from res_mapped (see map.h), which keeps MEGASPUTM's guarantee that at
 * least 16K from the start of the resource is visible.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef SPUTM_MEMMAP_H
#define SPUTM_MEMMAP_H

/* ---- CPU slots ------------------------------------------------------ */
#define SLOT_RUNTIME     0  /* $0000-$1FFF  direct page, stack, runtime  */
#define SLOT_CODE_WINDOW 1  /* $2000-$3FFF  banked code modules          */
#define SLOT_MAIN_LO     2  /* $4000-$5FFF  main code                    */
#define SLOT_MAIN_HI     3  /* $6000-$7FFF  main code and globals        */
#define SLOT_DATA0       4  /* $8000-$9FFF  data window, first 8K        */
#define SLOT_DATA1       5  /* $A000-$BFFF  data window                  */
#define SLOT_DATA2       6  /* $C000-$DFFF  data window, last 8K         */
#define SLOT_TOP         7  /* $E000-$FDFF  globals; $FE00-$FEFF is the  */
                            /* constant page (vectors), $FF00 up is I/O  */

#define CODE_WINDOW_ADDR 0x2000
#define DATA_WINDOW_ADDR 0x8000
#define DATA_WINDOW_SIZE 0x6000   /* 24K */

/* ---- Physical blocks ------------------------------------------------ */
#define BLK_SCREEN_A     0x00  /* 4 blocks, 32,000 bytes used */
#define BLK_SCREEN_B     0x04  /* 4 blocks                    */
#define BLK_ROOM_BITMAP  0x08  /* 8 blocks, up to 960x128 4bpp */
#define BLK_ROOM_MASK    0x10  /* 2 blocks, 960x128 1bpp       */
#define BLK_OBJECT_CACHE 0x12  /* 4 blocks                    */
#define BLK_ACTOR_WORK   0x16  /* 2 blocks                    */
#define BLK_MODULES      0x18  /* 8 blocks of banked code      */
#define BLK_HEAP_FIRST   0x20  /* resource heap, contiguous    */
#define BLK_HEAP_COUNT   21    /* $20-$34, 168K                */
#define BLK_NEAR_DATA    0x35  /* 3 blocks: what UNMAP_DS maps */

/* Banked code modules, one block each (MEGASPUTM's names in map.h). */
#define BLK_MOD_SCRIPT     (BLK_MODULES + 0)  /* default code window   */
#define BLK_MOD_MAIN_PRIV  (BLK_MODULES + 1)
#define BLK_MOD_DISKIO     (BLK_MODULES + 2)
#define BLK_MOD_GFX        (BLK_MODULES + 3)
#define BLK_MOD_GFX2       (BLK_MODULES + 4)
#define BLK_MOD_SOUND      (BLK_MODULES + 5)
#define BLK_MOD_HELPSCREEN (BLK_MODULES + 6)

/* Blocks Disk BASIC leaves in the CPU map at boot */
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
#define SCREEN_BYTES_PER_ROW 160

#endif
