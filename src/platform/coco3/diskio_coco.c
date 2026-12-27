/* SPUTM-CoCo - the engine's disk calls (src/diskio.h) on the CoCo 3
 *
 * MEGASPUTM reads its LFL files from D81 images through the MEGA65's
 * floppy controller. Here every resource is a directory entry on the
 * game's own disks (gamedisk.c, format 2), read straight into the resource
 * heap. Disk swaps are asked for through gamedisk_swap_hook.
 *
 * Saved games go on a save disk of their own (made by mkgamedisks.py with
 * the game disks, as MEGASPUTM has ZAKSAVES.D81): raw sectors in track
 * order like a data disk, a label in sector 0 (disk number $FF), then
 * SAVE_SLOTS slots of SLOT_SECTORS sectors: a header sector ("SAVE", the
 * length, big-endian) and the saved stream. The engine names a slot by the
 * last character of the file name ("ZAK.SAV.3" is slot 3).
 *
 * A slot's data need not be in its own place: there is one data area more
 * than there are slots (the last SLOT_SECTORS - 1 sectors of a 40-track
 * disk), and the header says which one it uses. A save is written to an area
 * no header names, and only then is the slot's header rewritten, so a failed
 * save leaves the old one as it was. Header bytes 6 (area + 1) and 7-8 (a
 * 16-bit sum of the stream) are 0 in saves from before this; those use the
 * slot's own area and have no sum. Data passes sector by sector through a
 * buffer in the engine's always-mapped data block.
 *
 * Whatever the caller has mapped stays mapped.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "diskio.h"
#include "resource.h"
#include "index.h"
#include "vm.h"
#include "util.h"
#include "platform.h"
#include "memmap.h"
#include "gamedisk.h"
#include "fdc.h"
void fastcopy(void *dst, const void *src, uint16_t n);   /* comp_rows.asm */
#include "map.h"
#ifndef SCUMM_V3
/* res_normalize.asm */
uint8_t v2_normalize(uint8_t block,uint16_t offset,uint16_t length,
                     uint8_t kind);
#endif
#ifdef C64_ACTORS
#include "c64_costume.h"
#endif
#ifdef SCUMM_V3
#include "v3_lfl_banked.h"
#include "v3_lfl_disk.h"
#include "v3_lfl_index_load.h"
#include "v3_lfl_locate.h"
#include "v3_lfl_index.h"
#include "v3_room_normalize.h"
/* v3_costume.asm */
uint8_t v3_normalize(uint8_t block,uint16_t offset,uint16_t length,
                     uint8_t kind);
#include "objects_v3.h"
#ifdef SCUMM_V4
#include "v4_lec.h"
#endif

/* A saved memory register is written back: past 512K its bits 6-7 read as
 * junk. */
#define SAVE_MASK & 0x3F
extern v3_lfl_disk native_lfl_disk;
extern v3_lfl_location native_pending;
extern uint16_t native_tables_size;
extern uint8_t native_pending_kind;
#if defined(SCUMM_V3_FULLHEIGHT)
extern uint8_t sound_music_on;
void diskio_lfl_cache_prefetch(uint8_t file);
#endif
#endif

void engine_prompt(const char *msg);

#define BLK_DIRECTORY   BLK_DISK_DIR      /* (not the actor canvases: they */
#define BLK_SCRATCH     BLK_DISK_SCRATCH  /*  fill BLK_ACTOR_WORK)         */
#define MOTOR_OFF_TICKS 120

#define SAVE_DISK       0xFF
#define SLOT_SECTORS    96
#define SAVE_SLOTS      14                /* (1440 - 1) / 96 */
#define SAVE_MAX        ((SLOT_SECTORS - 1) * 256u)
#define DATA_BLOCK_ADDR 0xE000u

#ifdef SCUMM_V3
extern uint16_t pending_entry;
#else
static uint16_t pending_entry;
#endif
#ifdef SCUMM_V3
extern uint8_t  motor_ticks;
#else
static uint8_t  motor_ticks;
#endif

#ifdef SCUMM_V3
/* The first reset follows index loading before scripts can modify objects. */
static uint8_t native_index_fresh;
/* Original object records in $3e, compact resource tables in $38:$1700.
 * The script VM still keeps a v2-style owner/state mirror for drawing. */
static uint8_t native_load_index(void)
{
#ifdef SCUMM_V4
  uint16_t i;
  if (!v4_lec_index()) return 0;
#else
  uint8_t scratch[64];
  uint16_t objects, tables, i;
  if (!v3_lfl_index_load(&native_lfl_disk, v3_lfl_disk_read, v3_lfl_disk_length,
                         0, v3_lfl_index_sink, scratch, sizeof scratch,
                         V3_NUM_OBJECTS, 0x800, &objects, &tables)) return 0;
  if (objects != V3_NUM_OBJECTS) return 0;
  native_tables_size=tables;
#endif
  for(i=0;i<NUM_GAME_OBJECTS;++i) {
    uint8_t owner_state=v3_obj_byte(i,V3_OBJ_OWNER_STATE);
    uint8_t value=owner_state & 0x0f;
    if(owner_state & 0xf0) value |= OBJ_STATE;
    if(v3_obj_byte(i,2) & 0x80) value |= OBJ_CLASS_UNTOUCHABLE;
    vm_state.global_game_objects[i]=value;
  }
  motor_ticks=0;
  return 1;
}
#endif

void diskio_init(void)
{
}

uint8_t diskio_load_index(void)
{
  if (gamedisk_open(BLK_DIRECTORY) != GAMEDISK_OK) {
    return 0;
  }
#ifdef SCUMM_V3
  if (!v3_lfl_disk_open(&native_lfl_disk) || !native_load_index()) return 0;
  native_index_fresh=1;
#endif
  lang = LANG_EN;
  return 1;
}

void diskio_load_game_objects(void)
{
#ifdef SCUMM_V3
  if (native_index_fresh) { native_index_fresh=0; return; }
  if (!native_load_index()) fatal_error(ERR_INDEX_LOAD_FAILED);
#else
  gamedisk_entry_t e;
  uint8_t saved = mmu_current(SLOT_DATA0);
  uint8_t *src;
  uint16_t i, n;
  if (gamedisk_load(0, BLK_SCRATCH, 0) != GAMEDISK_OK) {
    fatal_error(ERR_INDEX_LOAD_FAILED);
  }
  motor_ticks = 0;
  gamedisk_entry(0, &e);
  n = e.length < NUM_GAME_OBJECTS ? e.length : (uint16_t)NUM_GAME_OBJECTS;
  mmu_map(SLOT_DATA0, BLK_SCRATCH);
  src = (uint8_t *)DATA_WINDOW_ADDR;
  for (i = 0; i < n; ++i) {
    vm_state.global_game_objects[i] = src[i];
  }
  mmu_map(SLOT_DATA0, saved);
#endif
}

#ifdef SCUMM_V3
#ifdef SCUMM_V4
static uint16_t v4_pending;      /* the length of what v4_lec_find found */
#else
/* A resource of `kind` in the original LFL files: its length (it is native_pending
 * now), 0 if there is none. */
static uint16_t native_find(uint8_t kind, uint8_t id)
{
  uint8_t file, saved, found;
  uint16_t offset;
  saved=MAP_MMU(SLOT_DATA0) SAVE_MASK;
  MAP_MMU(SLOT_DATA0)=BLK_DISK_DIR;
  found=v3_lfl_tables_find((const uint8_t *)0x9700,native_tables_size,kind,id,&file,&offset);
  MAP_MMU(SLOT_DATA0)=saved;
#ifdef SCUMM_V3_FULLHEIGHT
  if (found && kind==V3_LFL_ROOM && !sound_music_on) diskio_lfl_cache_prefetch(file);
#endif
  if (!found || !v3_lfl_locate_offset(file,offset,&native_lfl_disk,
                                       v3_lfl_disk_read,v3_lfl_disk_length,&native_pending)) return 0;
  return native_pending.length;
}

/* native_pending into the blocks from `base`, from byte `start` on; 0 if it won't read */
static uint8_t native_copy(uint8_t base, uint16_t start)
{
  uint8_t scratch[64], saved, block;
  uint16_t done=0, n, i, dest;
  while(done<native_pending.length) {
    n=native_pending.length-done;
    if(n>sizeof scratch)n=sizeof scratch;
    if(!v3_lfl_disk_read(&native_lfl_disk,native_pending.file,
                         (uint32_t)native_pending.offset+done,scratch,n)) return 0;
    dest=start+done;
    block=base+(uint8_t)(dest >> 13);
    dest &= 0x1fff;
    saved=MAP_MMU(SLOT_DATA0) SAVE_MASK;
    MAP_MMU(SLOT_DATA0)=block;
    fastcopy((uint8_t *)0x8000+dest,scratch,n);
    MAP_MMU(SLOT_DATA0)=saved;
    done+=n;
  }
  return 1;
}

#if defined(GAME_LOOM) || defined(GAME_INDY3)
extern uint8_t sound_fm_here;        /* (sound.h) */
#endif
#ifdef GAME_INDY3
#define MT32_FILE 88
extern uint8_t sound_midi;           /* (sound.h) */
#endif

#endif
/* Sound `id` into the sound area's `max` blocks from `block`; its length, 0 if
 * there is no such sound or it does not fit. */
uint16_t diskio_native_sound(uint8_t id, uint8_t block, uint8_t max)
{
#ifdef SCUMM_V4
  return v4_lec_sound(id,block,(uint16_t)max<<13);    /* its PCjr track */
#else
  uint16_t len, limit=(uint16_t)max<<13;
  if (block + max == BLK_SOUND_AREA + BLK_SOUND_COUNT) limit+=SOUND_SPILL;
#ifdef GAME_INDY3
  /* With an MT-32, a music sound's track comes from 88.LFL instead (made by
   * tools/coco3/mkindymt32.py: one after another, in this order), so the
   * game's own index keeps the AdLib and PCjr music for everyone else. */
  if (sound_midi) {
    static const char music[] = { 29,35,38,39,40,41,42,54,66,67,69,70,0 };
    uint8_t k, i;
    for (k = 0; music[k] && (uint8_t)music[k] != id; ++k) {
    }
    if (music[k]) {
      uint16_t at = 0;
      uint8_t h[2];
      for (i = 0; i < k; ++i) {
        if (!v3_lfl_disk_read(&native_lfl_disk,MT32_FILE,at,h,2)) break;
        at += h[0] | ((uint16_t)h[1] << 8);
      }
      if (i == k &&
          v3_lfl_locate_offset(MT32_FILE,at,&native_lfl_disk,v3_lfl_disk_read,
                               v3_lfl_disk_length,&native_pending) &&
          native_pending.length <= limit && native_copy(block,0)) {
        return native_pending.length;
      }                                  /* (no 88.LFL: the game's own) */
    }
  }
#endif
  len=native_find(V3_LFL_SOUND,id);
  if (!len || len>limit) return 0;
#if defined(GAME_LOOM) || defined(GAME_INDY3)
  /* The length found is the first version's (the PCjr's): the AdLib block
   * follows it, with its own length, and is loaded with it (a sound without
   * one gets the start of whatever comes next, which the player refuses).
   * Only an FM chip has a use for it. */
  if (sound_fm_here) {
    uint8_t h[2];
    uint16_t more;
    if (v3_lfl_disk_read(&native_lfl_disk,native_pending.file,
                         (uint32_t)native_pending.offset+len,h,2)) {
      more=h[0] | ((uint16_t)h[1] << 8);
      if (more>=8 && more<=limit-len) native_pending.length=len+more;
    }
  }
#endif
  if (!native_copy(block,0)) return 0;
  return native_pending.length;
#endif
}

#ifdef GAME_MONKEY
uint8_t v3_native_priority(uint8_t block)
{
  uint8_t saved=MAP_MMU(SLOT_DATA0) SAVE_MASK, r;
  MAP_MMU(SLOT_DATA0)=block;
  r=((uint8_t *)0x8000)[6];            /* (after size u32 and 'WA') */
  MAP_MMU(SLOT_DATA0)=saved;
  return r;
}
#endif

#if defined(GAME_LOOM) || defined(GAME_INDY3)
/* 1 if the sound resource in `block` is a Roland one (size, 2 bytes, C8 and
 * a flag: 0 as Loom's upgrade has it; 1 in Indy 3's, whose own PCjr music is
 * priority 200, restartable 0) */
#ifdef GAME_INDY3
#define ROLAND_FLAG 1
#else
#define ROLAND_FLAG 0
#endif
uint8_t v3_native_roland(uint8_t block)
{
  uint8_t saved=MAP_MMU(SLOT_DATA0) SAVE_MASK, r;
  MAP_MMU(SLOT_DATA0)=block;
  r=((uint8_t *)0x8000)[4]==0xC8 && ((uint8_t *)0x8000)[5]==ROLAND_FLAG;
  MAP_MMU(SLOT_DATA0)=saved;
  return r;
}

/* the priority of the PCjr resource in `block` (its fifth byte) */
uint8_t v3_native_priority(uint8_t block)
{
  uint8_t saved=MAP_MMU(SLOT_DATA0) SAVE_MASK, r;
  MAP_MMU(SLOT_DATA0)=block;
  r=((uint8_t *)0x8000)[4];
  MAP_MMU(SLOT_DATA0)=saved;
  return r;
}
#endif
#endif

uint16_t diskio_start_resource_loading(uint8_t type, uint8_t id)
{
#ifdef SCUMM_V4
  uint8_t kind;
  switch(type) {
    case RES_TYPE_ROOM: kind=V4_LEC_ROOM; break;
    case RES_TYPE_COSTUME: kind=V4_LEC_COSTUME; break;
    case RES_TYPE_SCRIPT: kind=V4_LEC_SCRIPT; break;
    default: return 0;
  }
  v4_pending=v4_lec_find(kind,id);
  if (!v4_pending) fatal_error(ERR_RESOURCE_NOT_FOUND);
  return v4_pending;
#elif defined(SCUMM_V3)
  uint8_t kind;
  uint16_t len;
  switch(type) {
    case RES_TYPE_ROOM: kind=V3_LFL_ROOM; break;
    case RES_TYPE_COSTUME: kind=V3_LFL_COSTUME; break;
    case RES_TYPE_SCRIPT: kind=V3_LFL_SCRIPT; break;
    default: return 0;
  }
  len=native_find(kind,id);
  /* resource.c's uint8 page count cannot represent 256 pages. */
  if (!len || len > 0xff00u) {
    fatal_error(ERR_RESOURCE_NOT_FOUND);
    return 0;
  }
  native_pending_kind=kind;
  return len;
#else
  gamedisk_entry_t e;
  switch (type) {
    case RES_TYPE_ROOM:
      pending_entry = id;
      break;
    case RES_TYPE_COSTUME:
      pending_entry = GAMEDISK_COSTUME(id);
      break;
    case RES_TYPE_SCRIPT:
      pending_entry = GAMEDISK_SCRIPT(id);
      break;
    default:
      return 0;               /* sounds come from the sound banks */
  }
  gamedisk_entry(pending_entry, &e);
  if (!e.disk) {
    fatal_error(ERR_RESOURCE_NOT_FOUND);
  }
  return e.length;
#endif
}

/* A sound was just read (sound_coco.c): the motor goes off later as after
 * any other read. */
void diskio_motor_used(void)
{
  motor_ticks = 0;
}

/* (Monkey Island has none: nothing of a v4 game was ever put in it, and its
 * sound area and the blocks past it are shared out in memmap.h) */
#ifndef SCUMM_V4
/* ---- resource cache ----------------------------------------------------
 * MEGASPUTM keeps the whole game in the MEGA65's attic RAM, so a resource
 * dropped from the 64K heap comes back without a disk read. Here a copy of
 * every resource read from disk goes into a ring of 256-byte pages in the
 * blocks nothing else uses (memmap.h, BLK_CACHE_*); a resource asked for
 * again is copied from there. The oldest entries make way for new ones. */

/* Where the pages are: whole blocks nobody else uses, the unused ends of
 * blocks (past screen B and the view mask, the room picture's and mask's
 * last blocks: those hold the widest room, 960 pixels), then the sound
 * area. The sound area is the sounds' first: pages in a block holding a
 * sound that is playing are skipped, a loaded sound that isn't playing is
 * dropped to make way, and a sound loaded over cached pages drops them
 * (diskio_cache_drop_block). 82K in all on a 512K CoCo 3; with a RAM
 * expansion (1MB or 2MB: the MMU takes block numbers past $3F), every
 * block past the first 512K is cache too, up to 1.5MB more. */
/* Full-height v3 uses $0e-$17 for composite/room strips and $2a-$2c
 * for masks. The former view mask in screen A's tail moves to $2c; its
 * tail from page 8 is therefore available to the cache. Enable this map
 * only alongside the full-height renderer, never with the old renderer. */
#if defined(SCUMM_V3_FULLHEIGHT)
#if !defined(SCUMM_V3) || XSID
#error SCUMM_V3_FULLHEIGHT requires v3 and no xSID
#endif
#ifdef GAME_LOOM
static const uint8_t seg_blk[] = {
  BLK_SOUND_AREA, BLK_SOUND_AREA + 1, BLK_SOUND_AREA + 2,
  BLK_SOUND_AREA + 3
};
static const uint8_t seg_first[] = { 0, 0, 0, 0 };
#define SEG_SOUND 0
#define BASE_PAGES (BLK_SOUND_COUNT * 32)
#elif defined(GAME_INDY3) || defined(GAME_MONKEY) /* (screen B's tail: v3_objcache.c; $34: a sound player) */
static const uint8_t seg_blk[] = {
  BLK_SCREEN_A + SCREEN_BLOCKS - 1,
  BLK_SOUND_AREA, BLK_SOUND_AREA + 1, BLK_SOUND_AREA + 2
#ifndef GAME_MONKEY                       /* (there: code bank 5 from $32) */
  , BLK_SOUND_AREA + 3, BLK_SOUND_AREA + 4
#endif
};
static const uint8_t seg_first[] = { 8, 0, 0, 0
#ifndef GAME_MONKEY
  , 0, 0
#endif
};
#define SEG_SOUND 1
#define BASE_PAGES (24 + BLK_SOUND_COUNT * 32)
#else
static const uint8_t seg_blk[] = {
  BLK_SCREEN_B + SCREEN_BLOCKS - 1, BLK_SCREEN_A + SCREEN_BLOCKS - 1,
  BLK_SOUND_AREA, BLK_SOUND_AREA + 1, BLK_SOUND_AREA + 2,
  BLK_SOUND_AREA + 3, BLK_SOUND_AREA + 4, BLK_SOUND_AREA + 5
};
/* $37 is reserved for the full-height strip decoder's workspace. Loom's
 * picture verbs have the screens' tails (v3_picverbs.c). */
static const uint8_t seg_first[] = { 8, 8, 0, 0, 0, 0, 0, 0 };
#define SEG_SOUND 2
#define BASE_PAGES (24 + 24 + 6 * 32)
#endif
#else
static const uint8_t seg_blk[] = {
#if XSID
  BLK_NEAR_DATA + 2, BLK_FREE_FIRST,      /* ($3D-$3E: the C64 sound driver) */
#elif defined(SCUMM_V3)
  BLK_NEAR_DATA + 2,              /* $3C-$3D code; $3E objects/driver */
#else
  BLK_NEAR_DATA + 2, BLK_FREE_FIRST, BLK_FREE_FIRST + 1, BLK_FREE_FIRST + 2,
#endif
#ifdef SCUMM_V3                   /* (v2: v2_objcache.c has screen B's tail) */
  BLK_SCREEN_B + SCREEN_BLOCKS - 1,
#endif
  BLK_VIEW_MASK, BLK_ROOM_BITMAP + 7, BLK_ROOM_MASK + 1,
  BLK_SOUND_AREA, BLK_SOUND_AREA + 1, BLK_SOUND_AREA + 2, BLK_SOUND_AREA + 3,
  BLK_SOUND_AREA + 4
#if defined(SCUMM_V3) && !defined(SFX_OVL)
  , BLK_SOUND_AREA + 5
#endif
};
#if XSID
static const uint8_t seg_first[] = { 0, 0, 8, 28, 16, 28, 0, 0, 0, 0, 0 };
#define SEG_SOUND    6                     /* the first sound area segment */
#define BASE_PAGES   (2 * 32 + 24 + 4 + 16 + 4 + BLK_SOUND_COUNT * 32)
#elif defined(SCUMM_V3)
static const uint8_t seg_first[] = { 0, 8, 28, 16, 28, 0, 0, 0, 0, 0, 0 };
#define SEG_SOUND 5
#define BASE_PAGES (32 + 24 + 4 + 16 + 4 + 6 * 32)
#else
static const uint8_t seg_first[] = { 0, 0, 0, 0, 28, 16, 28, 0, 0, 0, 0, 0 };
#define SEG_SOUND    7                     /* the first sound area segment */
#define BASE_PAGES   (4 * 32 + 4 + 16 + 4 + BLK_SOUND_COUNT * 32)
#endif
#endif
#define SEG_N        ((uint8_t)sizeof seg_blk)
#define CACHE_PAGES  c_total
#define BLK_XRAM     0x40                  /* the first block past 512K */

static uint16_t c_total = BASE_PAGES;
uint8_t         x_blocks;                  /* blocks found past 512K (tests: PEEK) */
#ifdef SCUMM_V3
extern uint8_t  x_checked;
#else
static uint8_t  x_checked;
#endif

#ifdef SCUMM_V3
extern uint16_t c_entry[CACHE_SLOTS];      /* directory entry + 1, 0 = free */
#else
static uint16_t c_entry[CACHE_SLOTS];      /* directory entry + 1, 0 = free */
#endif
#ifdef SCUMM_V3
extern uint16_t c_page[CACHE_SLOTS];
#else
static uint16_t c_page[CACHE_SLOTS];
#endif
#ifdef SCUMM_V3
extern uint8_t  c_pages[CACHE_SLOTS];
#else
static uint8_t  c_pages[CACHE_SLOTS];
#endif
#ifdef SCUMM_V3
extern uint8_t  c_next_slot;
#else
static uint8_t  c_next_slot;
#endif
#ifdef SCUMM_V3
extern uint16_t c_head;                    /* next free page of the ring */
#else
static uint16_t c_head;                    /* next free page of the ring */
#endif
uint16_t diskio_cache_hits, diskio_cache_misses;

uint8_t sound_coco_block_playing(uint8_t block);   /* sound_coco.c */
void sound_coco_release_block(uint8_t block);

/* RAM past 512K: block numbers $40 and up that are memory of their own
 * (on a 512K machine they are the first 512K again). Each 512K step is
 * written to through block $40, $80 or $C0 and read back through block
 * $00: a change there means the step isn't there. Slot 4 only, which no
 * interrupt handler uses (they keep their slots' block numbers in 6
 * bits). Run once, before the cache first stores anything. */
static void detect_xram(void)
{
  uint8_t saved = mmu_current(SLOT_DATA0);
  volatile uint8_t *probe = (volatile uint8_t *)(DATA_WINDOW_ADDR + 0x1FFF);
  uint8_t b, a0, a1, ab;
  x_checked = 1;
  for (b = BLK_XRAM; b != 0; b += BLK_XRAM) {
    mmu_map(SLOT_DATA0, 0x00);
    a0 = *probe;
    mmu_map(SLOT_DATA0, b);
    ab = *probe;
    *probe = (uint8_t)(a0 ^ 0xA5);
    mmu_map(SLOT_DATA0, 0x00);
    a1 = *probe;
    if (a1 != a0) {                        /* the same memory: not there */
      *probe = a0;
      break;
    }
    mmu_map(SLOT_DATA0, b);
    *probe = ab;
    x_blocks += BLK_XRAM;
  }
  mmu_map(SLOT_DATA0, saved);
#ifdef POSE_CACHE
  c_total = (uint16_t)(BASE_PAGES + (uint16_t)(x_blocks ? x_blocks - 16 : 0) * 32);
#else
  c_total = (uint16_t)(BASE_PAGES + (uint16_t)x_blocks * 32);
#endif
}


/* Page p of the cache: its block and offset; its segment in *seg. */
static uint8_t cache_loc(uint16_t p, uint16_t *off, uint8_t *seg)
{
  uint8_t i;
  if (p >= BASE_PAGES) {                   /* RAM past 512K */
    p -= BASE_PAGES;
    *off = (p & 31) << 8;
    *seg = SEG_N;
    return (uint8_t)(BLK_XRAM + (p >> 5));
  }
  for (i = 0; i < SEG_N; ++i) {
    uint8_t n = (uint8_t)(32 - seg_first[i]);
    if (p < n) {
      *off = (uint16_t)(seg_first[i] + p) << 8;
      *seg = i;
      return seg_blk[i];
    }
    p -= n;
  }
  *seg = 0xFF;
  return 0;
}

/* Copy `length` bytes between page-aligned places, 256 bytes at a time:
 * the cache page in slot 4 (its block number may be past $3F: see
 * detect_xram), the heap in slot 5. Each page with IRQ masked: the xSID's
 * driver maps slots 4-6 from the IRQ and puts back 6-bit block numbers,
 * which would lose a block past $3F. */
uint8_t diskio_copy_cc;
static void copy_pages(uint8_t from_cache, uint16_t cpage, uint8_t heap_blk, uint16_t heap_off,
                       uint16_t length)
{
  uint8_t saved[MAP_DS_SAVE_SIZE];
  uint8_t seg;
  map_save_ds(saved);
  while (length) {
    uint16_t n = length > 256u ? 256u : length;
    uint16_t coff;
    uint8_t cblk = cache_loc(cpage, &coff, &seg);
    asm {
        tfr     cc,a
        sta     _diskio_copy_cc
        orcc    #$10
    }
    if (from_cache) {
      mmu_map(SLOT_DATA0, cblk);
      mmu_map(SLOT_DATA1, heap_blk);
      fastcopy((uint8_t *)0xA000 + heap_off, (uint8_t *)0x8000 + coff, n);
    }
    else {
      mmu_map(SLOT_DATA0, cblk);
      mmu_map(SLOT_DATA1, heap_blk);
      fastcopy((uint8_t *)0x8000 + coff, (uint8_t *)0xA000 + heap_off, n);
    }
    asm {
        lda     _diskio_copy_cc
        tfr     a,cc
    }
    length -= n;
    ++cpage;
    heap_off += 256;
    if (heap_off >= 0x2000) {
      heap_off = 0;
      ++heap_blk;
    }
  }
  map_restore_ds(saved);
}

static uint8_t cache_find(uint16_t entry)
{
  uint8_t i;
  for (i = 0; i < CACHE_SLOTS; ++i) {
    if (c_entry[i] == entry + 1) {
      return i;
    }
  }
  return 0xFF;
}

/* A sound was loaded into this block: what the cache had there is gone. */
void diskio_cache_drop_block(uint8_t block)
{
  uint8_t i, seg;
  uint16_t off;
  for (i = 0; i < CACHE_SLOTS; ++i) {
    if (c_entry[i]) {
      uint16_t p;
      for (p = c_page[i]; p < c_page[i] + c_pages[i]; ++p) {
        if (cache_loc(p, &off, &seg) == block && seg >= SEG_SOUND && seg < SEG_N) {
          c_entry[i] = 0;
          break;
        }
      }
    }
  }
}

/* The first page from `from` that a run of `pages` can start at, clear of
 * sound area blocks with a sound playing; CACHE_PAGES if there is none. */
static uint16_t cache_run(uint16_t from, uint16_t pages)
{
  uint16_t start = from, p, off;
  uint8_t seg, tries = 0;
  for (;;) {
    if (start + pages > CACHE_PAGES) {
      if (++tries > 1) {
        return CACHE_PAGES;
      }
      start = 0;                           /* wrap: a resource stays in one run */
    }
    for (p = start; p < start + pages; ++p) {
      uint8_t blk = cache_loc(p, &off, &seg);
      if (seg >= SEG_SOUND && seg < SEG_N && sound_coco_block_playing(blk)) {
        break;
      }
    }
    if (p == start + pages) {
      return start;
    }
    start = (uint16_t)(p + 32 - (off >> 8));  /* on past that block */
  }
}

static void cache_put(uint16_t entry, uint8_t heap_blk, uint16_t heap_off, uint16_t length)
{
  uint16_t pages = (length + 255) >> 8;
  uint16_t end, p, off;
  uint8_t i, j, seg, last = 0xFF;
  if (!x_checked) {
    detect_xram();
  }
  if (pages > 255 || pages > CACHE_PAGES) {
    return;
  }
  c_head = cache_run(c_head, pages);
  if (c_head == CACHE_PAGES) {
    c_head = 0;
    return;
  }
  end = c_head + pages;
  for (i = 0; i < CACHE_SLOTS; ++i) {      /* make way */
    if (c_entry[i] && c_page[i] < end && c_page[i] + c_pages[i] > c_head) {
      c_entry[i] = 0;
    }
  }
  for (p = c_head; p < end; ++p) {         /* sounds loaded there go too */
    uint8_t blk = cache_loc(p, &off, &seg);
    if (seg >= SEG_SOUND && seg < SEG_N && blk != last) {
      sound_coco_release_block(blk);
      last = blk;
    }
  }
  i = c_next_slot;
  if (c_entry[i]) {
    /* Sound loads and overlapping page runs can leave directory holes.
     * Reuse one before dropping an unrelated resource that is still
     * cached. Keep the eviction cursor when filling a different hole. */
    for (j = 0; j < CACHE_SLOTS; ++j) {
      if (!c_entry[j]) {
        i = j;
        break;
      }
    }
  }
  if (i == c_next_slot) {
    c_next_slot = (uint8_t)((c_next_slot + 1) % CACHE_SLOTS);
  }
  c_entry[i] = entry + 1;
  c_page[i] = c_head;
  c_pages[i] = (uint8_t)pages;
  copy_pages(0, c_head, heap_blk, heap_off, length);
  c_head = end;
}

#ifdef SCUMM_V3
/* Cache a decoded prefix of one LFL under an entry namespace disjoint from
 * resource entries. During fill it is unpublished; failures leave no hit.
 * Shares the ordinary page allocator and sound-block invalidation rules. */
static uint8_t lfl_cache_filling;
#define LFL_CACHE_KEY(file) ((uint16_t)0x8000u+(file))
uint16_t diskio_lfl_cache_read(uint8_t file,uint32_t at,uint8_t *dst,uint16_t count)
{
  uint8_t i, saved, seg;
  uint16_t page, offset, n, off, k, copied;
  uint32_t available;
  if(lfl_cache_filling) return 0;
  i=cache_find(LFL_CACHE_KEY(file));
  if(i==0xff) return 0;
  available=(uint32_t)c_pages[i]*256;
  if(at>=available) return 0;
  available-=at;
  if(available<count) count=(uint16_t)available;
  copied=count;
  page=c_page[i]+(uint16_t)(at >> 8);offset=(uint16_t)at & 255;
  saved=MAP_MMU(SLOT_DATA0) SAVE_MASK;
  while(count) {
    uint8_t block=cache_loc(page,&off,&seg);
    n=256-offset;if(n>count)n=count;
    asm {
      tfr cc,a
      sta _diskio_copy_cc
      orcc #$10
    }
    MAP_MMU(SLOT_DATA0)=block;
    fastcopy(dst,(const uint8_t *)0x8000+off+offset,n);
    MAP_MMU(SLOT_DATA0)=saved;
    asm {
      lda _diskio_copy_cc
      tfr a,cc
    }
    dst+=n;count-=n;++page;offset=0;
  }
  return copied;
}
void diskio_lfl_cache_prefetch(uint8_t file)
{
  uint32_t length,done=0;
  uint16_t pages,start,end,p,off,n,k,low,high,mid;
  uint8_t i,seg,last=0xff,saved,buffer[128];
  if(sound_music_on || lfl_cache_filling || cache_find(LFL_CACHE_KEY(file))!=0xff) return;
  if(!v3_lfl_disk_length(&native_lfl_disk,file,&length) || !length) return;
  if(!x_checked) detect_xram();
  /* The existing cache directory holds at most 255 pages per entry. */
  if(length>0xff00UL) pages=255;
  else pages=(uint16_t)((length+255)>>8);
  if(pages>CACHE_PAGES) pages=CACHE_PAGES;
  /* Find the largest contiguous sound-safe run, including fragmented RAM. */
  low=0; high=pages;
  while(low<high) {
    mid=low+(high-low+1)/2;
    if(cache_run(c_head,mid)!=CACHE_PAGES) low=mid;
    else high=mid-1;
  }
  pages=low;
  if(!pages) return;
  start=cache_run(c_head,pages);
  if(length>(uint32_t)pages*256) length=(uint32_t)pages*256;
  end=start+pages;
  for(i=0;i<CACHE_SLOTS;++i)
    if(c_entry[i] && c_page[i]<end && c_page[i]+c_pages[i]>start) c_entry[i]=0;
  for(p=start;p<end;++p) {
    uint8_t block=cache_loc(p,&off,&seg);
    if(seg>=SEG_SOUND && seg<SEG_N && block!=last) {sound_coco_release_block(block);last=block;}
  }
  i=c_next_slot;
  if(c_entry[i]) {
    uint8_t j;
    for(j=0;j<CACHE_SLOTS;++j) if(!c_entry[j]) {i=j;break;}
  }
  c_entry[i]=0;
  lfl_cache_filling=1;
  while(done<length) {
    uint8_t block;
    n=sizeof buffer;
    if(length-done < n) n=(uint16_t)(length-done);
    if(!v3_lfl_disk_read(&native_lfl_disk,file,done,buffer,n)) {lfl_cache_filling=0;return;}
    p=start+(uint16_t)(done >> 8);block=cache_loc(p,&off,&seg);
    off+=(uint16_t)done & 255;
    saved=MAP_MMU(SLOT_DATA0) SAVE_MASK;
    asm {
      tfr cc,a
      sta _diskio_copy_cc
      orcc #$10
    }
    MAP_MMU(SLOT_DATA0)=block;
    fastcopy((uint8_t *)0x8000+off,buffer,n);
    MAP_MMU(SLOT_DATA0)=saved;
    asm {
      lda _diskio_copy_cc
      tfr a,cc
    }
    done+=n;
  }
  lfl_cache_filling=0;
  c_page[i]=start;c_pages[i]=(uint8_t)pages;c_entry[i]=LFL_CACHE_KEY(file)+1;
  if(i==c_next_slot)c_next_slot=(uint8_t)((c_next_slot+1)%CACHE_SLOTS);
  c_head=end;motor_ticks=0;
}
#endif

#else
uint8_t diskio_copy_cc;
uint8_t x_blocks;                  /* (pose_cache.c; nothing looks for RAM) */
#endif

void diskio_continue_resource_loading_page(res_page_t page)
{
#ifdef SCUMM_V4
  uint16_t len = v4_lec_load(page);
  uint8_t blk = (uint8_t)(BLK_HEAP_FIRST+(page >> 5));
  uint16_t off = (uint16_t)(page & 31)*256;
  uint8_t saved, costume;
  if (!len) {
    fatal_error(ERR_READ_TRACK_FAILED);
    return;
  }
  /* a costume's words are swapped, as v3's (a block tagged "CO") */
  saved = (uint8_t)(MAP_MMU(SLOT_DATA0) & 0x3F);
  MAP_MMU(SLOT_DATA0) = blk;
  costume = *(const char *)(0x8004 + off) == 'C' && *(const char *)(0x8005 + off) == 'O';
  MAP_MMU(SLOT_DATA0) = saved;
  if (costume && !v3_normalize(blk, off, len, 1)) {
    fatal_error(ERR_SECTOR_DATA_CORRUPT);
    return;
  }
  motor_ticks=0;
#elif defined(SCUMM_V3)
  if ((uint32_t)page*256 + native_pending.length > 0x10000UL ||
      !native_copy(BLK_HEAP_FIRST,(uint16_t)page*256)) {
    fatal_error(ERR_READ_TRACK_FAILED);
    return;
  }
  /* The disks hold the original files: swap their words now. */
  if (!v3_normalize(BLK_HEAP_FIRST+(page >> 5),
                    (uint16_t)(page & 31)*256,native_pending.length,
                    native_pending_kind)) {
    fatal_error(ERR_READ_TRACK_FAILED);
    return;
  }
  motor_ticks=0;
#else
  uint8_t heap_blk = (uint8_t)(BLK_HEAP_FIRST + (page >> 5));
  uint16_t heap_off = (uint16_t)(page & 0x1F) << 8;
  uint8_t r, i = cache_find(pending_entry);
  gamedisk_entry_t e;
  if (i != 0xFF) {
    gamedisk_entry(pending_entry, &e);
    copy_pages(1, c_page[i], heap_blk, heap_off, e.length);
    ++diskio_cache_hits;
    return;
  }
  ++diskio_cache_misses;
  r = gamedisk_load(pending_entry, heap_blk, heap_off);
  motor_ticks = 0;
  if (r == GAMEDISK_BAD_SUM) {
    fatal_error(ERR_SECTOR_DATA_CORRUPT);
  }
  if (r != GAMEDISK_OK) {
    fatal_error(ERR_READ_TRACK_FAILED);
  }
  gamedisk_entry(pending_entry, &e);
  /* The disk has the game's own bytes: convert them (the cache then keeps
   * the converted copy). */
#ifdef C64_ACTORS
  if (!(pending_entry >= GAMEDISK_MAX_ROOMS && pending_entry < GAMEDISK_SCRIPT(0) &&
        c64_costume(heap_blk, heap_off, e.length)))
#endif
  if (!v2_normalize(heap_blk, heap_off, e.length,
                    pending_entry < GAMEDISK_MAX_ROOMS ? 0 :
                    pending_entry < GAMEDISK_SCRIPT(0) ? 1 : 2)) {
    fatal_error(ERR_SECTOR_DATA_CORRUPT);
  }
  cache_put(pending_entry, heap_blk, heap_off, e.length);
#endif
}

void diskio_continue_resource_loading(uint8_t __huge *target_ptr)
{
  /* Only called with NULL (pre-caching): there is no disk cache here. */
  (void)target_ptr;
}

void diskio_check_motor_off(uint8_t elapsed_jiffies)
{
  if (motor_ticks < MOTOR_OFF_TICKS) {
    motor_ticks += elapsed_jiffies;
    if (motor_ticks >= MOTOR_OFF_TICKS) {
      fdc_motor_off();
    }
  }
}

/* ---- saved games ---------------------------------------------------- */

static uint8_t  sbuf[256];          /* in the data block, always mapped */
static uint16_t s_pos;              /* bytes of the stream so far */
static uint16_t s_len;              /* reading: its length */
static uint8_t  s_slot;
static uint8_t  s_error;
static uint8_t  s_area;             /* which data area the stream is in */
static uint8_t  s_verified;         /* reading: all of it has been read once */
static uint16_t s_sum;              /* writing: the stream's sum; reading: the header's */
#define SAVE_AREAS      (SAVE_SLOTS + 1)
uint8_t         diskio_save_slot;   /* set by vm_save_game before it writes */

/* sbuf is in low BSS (slot 0, physical block $39) in every build, so its
 * address is its offset in that block. */
#define SAVE_BUFFER_BLOCK BLK_ENGINE_LOW

static uint16_t sbuf_offset(void)
{
  return (uint16_t)sbuf;
}

/* raw sector index on the save disk -> track, side, sector */
static uint8_t save_io(uint16_t index, uint8_t block, uint16_t offset, uint8_t write)
{
  uint8_t track = (uint8_t)(index / 36);
  uint8_t side = (uint8_t)((index / 18) & 1);
  uint8_t sector = (uint8_t)(index % 18 + 1);
  uint8_t sound, bad;
  motor_ticks = 0;
  sound = *(volatile uint8_t *)0xFF23;           /* no hanging notes */
  *(volatile uint8_t *)0xFF23 = (uint8_t)(sound & 0xF7);
  bad = write ? fdc_write(track, side, sector, block, offset)
              : fdc_read(track, side, sector, block, offset);
  *(volatile uint8_t *)0xFF23 = sound;
  return bad;
}

static uint8_t read_sbuf(uint16_t index)
{
  return save_io(index, SAVE_BUFFER_BLOCK, sbuf_offset(), 0);
}

static uint8_t is_save_disk(void)
{
  if (read_sbuf(0)) {
    return 0;
  }
  return sbuf[0] == 'S' && sbuf[1] == 'P' && sbuf[2] == 'U' && sbuf[3] == 'T' &&
         sbuf[4] == 'M' && sbuf[6] == gamedisk_game && sbuf[7] == SAVE_DISK;
}

/* Make sure the save disk is in the drive; the next resource load asks for
 * the game disk again. */
static void need_save_disk(void)
{
  if (gamedisk_current == SAVE_DISK) {
    return;                             /* checked, and no game disk asked for since */
  }
  if (gamedisk_other_drive(SAVE_DISK, is_save_disk)) {
    return;                             /* in the other drive */
  }
  gamedisk_current = SAVE_DISK;
  while (!is_save_disk()) {
    fdc_motor_off();
    gamedisk_wanted = SAVE_DISK;        /* (for test scripts, as for game disks) */
    engine_prompt("Insert the save disk and press a key");
    gamedisk_forget();
  }
  gamedisk_note(SAVE_DISK);
  gamedisk_wanted = 0;
}

static uint8_t slot_of(const char *filename)
{
  uint8_t n = 0;
  while (filename[n]) {
    ++n;
  }
  n = n ? (uint8_t)(filename[n - 1] - '0') : 0;
  return n < SAVE_SLOTS ? n : 0;
}

static uint16_t slot_base(uint8_t slot)
{
  return 1 + (uint16_t)slot * SLOT_SECTORS;
}

uint8_t diskio_is_real_drive(void) { return 1; }
void diskio_switch_to_real_drive(void) {}

void diskio_insert_savegames_image(void)
{
  need_save_disk();
}

/* One message for all of them: the fixed data window is nearly full. */
static void save_error(void)
{
  engine_prompt("Save disk error. Press a key");
}

static uint16_t area_base(uint8_t area)
{
  return area < SAVE_SLOTS ? (uint16_t)(slot_base(area) + 1) : (uint16_t)(1 + SAVE_SLOTS * SLOT_SECTORS);
}

/* A slot's header: 0 it can't be read, 1 no save, 2 a save (s_area set). */
static uint8_t read_header(uint8_t slot)
{
  if (read_sbuf(slot_base(slot))) {
    return 0;
  }
  if (sbuf[0] != 'S' || sbuf[1] != 'A' || sbuf[2] != 'V' || sbuf[3] != 'E' || sbuf[6] > SAVE_AREAS) {
    return 1;
  }
  s_area = sbuf[6] ? (uint8_t)(sbuf[6] - 1) : slot;
  return 2;
}

uint8_t diskio_file_exists(const char *filename)
{
  need_save_disk();
  return read_header(slot_of(filename)) == 2;
}

void diskio_load_file(uint8_t disk_num, const char *filename, uint8_t __far *address)
{
  (void)disk_num; (void)filename; (void)address;
}

void diskio_open_for_reading(const char *filename, uint8_t file_type)
{
  uint8_t r;
  (void)file_type;
  need_save_disk();
  s_slot = slot_of(filename);
  s_pos = 0;
  s_len = 0;
  s_verified = 0;
  r = read_header(s_slot);
  if (r == 2) {
    s_len = ((uint16_t)sbuf[4] << 8) | sbuf[5];
    s_sum = ((uint16_t)sbuf[7] << 8) | sbuf[8];
    s_verified = sbuf[6] ? 0 : 2;          /* (2: an old save, with no sum) */
  }
  else if (r == 0) {
    save_error();
  }
}

/* The stream's current sector into sbuf. Once diskio_verify_save has read all
 * of it, a failure is passing: ask and try again rather than hand out zeros. */
static void read_stream_sector(void)
{
  while (s_pos >= s_len || read_sbuf(area_base(s_area) + (s_pos >> 8))) {
    if (s_pos >= s_len || s_verified != 1) {
      memset(sbuf, 0, sizeof sbuf);        /* past the end, or unreadable: zeros */
      break;
    }
    fdc_motor_off();
    save_error();
  }
}

/* Read the whole of the open save and check it, before any of the running game
 * is thrown away. 0 if it is good. */
uint8_t diskio_verify_save(void)
{
  uint16_t at, i, n, sum = 0;
  for (at = 0; at < s_len; at += n) {
    n = s_len - at;
    if (n > 256) {
      n = 256;
    }
    if (read_sbuf(area_base(s_area) + (at >> 8))) {
      break;
    }
    for (i = 0; i < n; ++i) {
      sum += sbuf[i];
    }
  }
  if (!s_len || at < s_len || (s_verified != 2 && sum != s_sum)) {
    s_len = 0;
    save_error();
    return 1;
  }
  s_verified = 1;
  if ((uint8_t)s_pos) {                    /* put back the sector being read */
    read_stream_sector();
  }
  return 0;
}

void diskio_read(uint8_t *target_ptr, uint16_t size)
{
  while (size) {
    uint8_t at = (uint8_t)s_pos;
    uint16_t n = 256 - at;
    if (at == 0) {
      read_stream_sector();
    }
    if (n > size) {
      n = size;
    }
    memcpy(target_ptr, sbuf + at, n);
    target_ptr += n;
    size -= n;
    s_pos += n;
  }
}

void diskio_close_for_reading(void)
{
  fdc_motor_off();
}

static void write_sbuf(uint16_t index)
{
  if (!s_error && save_io(index, SAVE_BUFFER_BLOCK, sbuf_offset(), 1)) {
    s_error = 1;
  }
}

/* Choose a data area no slot's header names (there is always one). */
void diskio_open_for_writing(void)
{
  uint16_t used = 0;
  uint8_t i, r;
  need_save_disk();
  s_slot = diskio_save_slot < SAVE_SLOTS ? diskio_save_slot : 0;
  s_pos = 0;
  s_sum = 0;
  s_error = 0;
  for (i = 0; i < SAVE_SLOTS; ++i) {
    r = read_header(i);
    if (r == 2) {
      used |= (uint16_t)1 << s_area;
    }
    else if (r == 0 && i != s_slot) {
      s_error = 1;                         /* can't tell what is free */
    }
  }
  for (i = SAVE_AREAS - 1; i && (used & ((uint16_t)1 << i)); --i) {
  }
  s_area = i;
  memset(sbuf, 0, sizeof sbuf);
}

void diskio_write(const uint8_t __huge *data, uint16_t size)
{
  while (size) {
    uint8_t at = (uint8_t)s_pos;
    uint16_t n = 256 - at;
    uint16_t i;
    if (n > size) {
      n = size;
    }
    if (s_pos + n > SAVE_MAX) {
      s_error = 1;                         /* too big for a slot */
      return;
    }
    memcpy(sbuf + at, (const uint8_t *)data, n);   /* with the caller's mapping */
    for (i = 0; i < n; ++i) {
      s_sum += sbuf[at + i];
    }
    data += n;
    size -= n;
    s_pos += n;
    if (((uint8_t)s_pos) == 0) {           /* a full sector */
      write_sbuf(area_base(s_area) + (s_pos >> 8) - 1);
    }
  }
}

void diskio_close_for_writing(const char *filename, uint8_t file_type)
{
  (void)filename; (void)file_type;
  need_save_disk();
  if ((uint8_t)s_pos) {                    /* the last, partial sector */
    write_sbuf(area_base(s_area) + (s_pos >> 8));
  }
  if (!s_error) {
    memset(sbuf, 0, sizeof sbuf);
    sbuf[0] = 'S'; sbuf[1] = 'A'; sbuf[2] = 'V'; sbuf[3] = 'E';
    sbuf[4] = (uint8_t)(s_pos >> 8);
    sbuf[5] = (uint8_t)s_pos;
    sbuf[6] = (uint8_t)(s_area + 1);
    sbuf[7] = (uint8_t)(s_sum >> 8);
    sbuf[8] = (uint8_t)s_sum;
    write_sbuf(slot_base(s_slot));         /* one sector: now it is the save */
  }
  fdc_motor_off();
  if (s_error) {
    if (fdc_last & 0x40) {
      engine_prompt("Save disk is write-protected. Press a key");
    }
    else {
      save_error();
    }
  }
}


