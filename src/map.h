/* SPUTM-CoCo - memory mapping for the CoCo 3
 *
 * Replaces MEGASPUTM's 45GS02 map.h with the same macro names, so engine
 * code keeps its structure:
 *
 *   MAP_CS_<module>      map a banked code module into the $2000 window
 *   UNMAP_CS             back to the default module (the script parser)
 *   UNMAP_DS             map the engine's near data (heap, inventory) at $8000
 *   SAVE_CS / RESTORE_CS, SAVE_DS / RESTORE_DS, SAVE_MAP / RESTORE_MAP
 *                        save and restore within one block of code
 *   SAVE_CS_AUTO_RESTORE, SAVE_DS_AUTO_RESTORE
 *                        save now, restore automatically when the
 *                        function returns (by any return path)
 *
 * The data window is 24K (slots 4-6). map_ds_resource() maps the three
 * 8K blocks holding a resource and sets res_mapped to its first byte, at
 * $8000-$9FFF; at least 16K after res_mapped is visible. Engine code that
 * used the MEGA65's fixed RES_MAPPED address uses res_mapped instead.
 *
 * The macros declare locals, so each SAVE_* may appear once per block.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef SPUTM_MAP_H
#define SPUTM_MAP_H

#include "stdint.h"
#include "memmap.h"

#define MAP_MMU(slot) (*(volatile uint8_t *)(0xFFA0 + (slot)))

/* First byte of the resource (or heap page) mapped last. */
extern uint8_t *res_mapped;

/* ---- code window -------------------------------------------------------- */
#ifdef SPUTM_BANKLINK
/* The engine build: tools/coco3/banklink.py maps the right bank for every
 * call into banked code, so the code window is never mapped by hand. */
#define MAP_CS_MAIN_PRIV
#define MAP_CS_DISKIO
#define MAP_CS_GFX
#define MAP_CS_GFX2
#define MAP_CS_GFX_HELPSCREEN
#define MAP_CS_SOUND
#define UNMAP_CS
#define UNMAP_CS_GFX_HELPSCREEN
#else
#define MAP_CS_MAIN_PRIV       MAP_MMU(SLOT_CODE_WINDOW) = BLK_MOD_MAIN_PRIV;
#define MAP_CS_DISKIO          MAP_MMU(SLOT_CODE_WINDOW) = BLK_MOD_DISKIO;
#define MAP_CS_GFX             MAP_MMU(SLOT_CODE_WINDOW) = BLK_MOD_GFX;
#define MAP_CS_GFX2            MAP_MMU(SLOT_CODE_WINDOW) = BLK_MOD_GFX2;
#define MAP_CS_GFX_HELPSCREEN  MAP_MMU(SLOT_CODE_WINDOW) = BLK_MOD_HELPSCREEN;
#define MAP_CS_SOUND           MAP_MMU(SLOT_CODE_WINDOW) = BLK_MOD_SOUND;
#define UNMAP_CS               MAP_MMU(SLOT_CODE_WINDOW) = BLK_MOD_SCRIPT;
#define UNMAP_CS_GFX_HELPSCREEN UNMAP_CS
#endif


/* ---- data window -------------------------------------------------------- */
#define UNMAP_DS               map_ds_near();
#define UNMAP_ALL              { UNMAP_CS UNMAP_DS }

/* ---- save and restore within a block -------------------------------------- */
#ifdef SPUTM_BANKLINK
#define SAVE_CS
#define RESTORE_CS
#else
#define SAVE_CS     uint8_t map_saved_cs_ = MAP_MMU(SLOT_CODE_WINDOW) & 0x3F;
#define RESTORE_CS  MAP_MMU(SLOT_CODE_WINDOW) = map_saved_cs_;
#endif
#define SAVE_DS     uint8_t map_saved_ds_[MAP_DS_SAVE_SIZE]; map_save_ds(map_saved_ds_);
#define RESTORE_DS  map_restore_ds(map_saved_ds_);
#define SAVE_MAP    SAVE_CS SAVE_DS
#define RESTORE_MAP RESTORE_DS RESTORE_CS

/* ---- save now, restore on return --------------------------------------------
 * The helper records the mapping and the function's return address on a
 * small stack and points the return address at a restore routine. The
 * local makes sure CMOC gives the function a stack frame (U), which the
 * helper relies on. */
/* The local only makes sure the function has a stack frame (U) for the
 * trampoline to hook; it is named per line so a function can arm twice. */
#define MAP_CAT2_(a, b) a##b
#define MAP_CAT_(a, b) MAP_CAT2_(a, b)
#ifdef SPUTM_BANKLINK
#define SAVE_CS_AUTO_RESTORE
#else
#define SAVE_CS_AUTO_RESTORE   uint8_t MAP_CAT_(map_auto_cs_, __LINE__) = 0; \
                               map_arm_auto_cs(&MAP_CAT_(map_auto_cs_, __LINE__));
#endif
#define SAVE_DS_AUTO_RESTORE   uint8_t MAP_CAT_(map_auto_ds_, __LINE__) = 0; \
                               map_arm_auto_ds(&MAP_CAT_(map_auto_ds_, __LINE__));

/* ---- functions ------------------------------------------------------------ */
void map_init(void);
void map_ds_near(void);
/* Slots 4-6 and res_mapped (whose value depends on the mapping). */
#define MAP_DS_SAVE_SIZE 5
void map_save_ds(uint8_t *saved);
void map_restore_ds(const uint8_t *saved);

/* Map heap page `page` (256-byte units from the start of the resource
 * heap) into the data window and return a pointer to it. */
uint8_t *map_ds_heap_page(uint16_t page);
#define map_ds_resource(page) map_ds_heap_page(page)

/* Map a physical address (0-$7FFFF) into the data window and return a
 * pointer to it; replaces MEGASPUTM's map_ds_ptr for __huge pointers. */
uint8_t *map_ds_phys(uint32_t addr);

/* In map_coco.asm. Called only through the AUTO_RESTORE macros. */
void map_arm_auto_cs(uint8_t *frame_anchor);
void map_arm_auto_ds(uint8_t *frame_anchor);
extern uint8_t map_auto_depth;   /* entries on the restore stack */

#endif
