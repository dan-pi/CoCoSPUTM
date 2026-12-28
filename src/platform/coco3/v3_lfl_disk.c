/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "v3_lfl_disk.h"
#include "gamedisk.h"
#include "map.h"
#include "memmap.h"
void fastcopy(void *dst, const void *src, uint16_t n);       /* fastcopy.asm */
/* n (1 to 256) bytes, each exclusive-ored with key (lfl_copy.asm) */
void lfl_copy(void *dst, const void *src, uint16_t n, uint8_t key);
#ifdef SCUMM_V4
#define KEY (file ? 0x69 : 0)                /* (000.LFL isn't scrambled) */
#else
#define KEY 0xFF
#endif
#define V3_LFL_SECTOR_OFFSET 0x0f00u
extern uint8_t sound_music_on;
#if defined(SCUMM_V3_FULLHEIGHT) && !defined(SCUMM_V4)    /* (v4: no resource cache) */
uint16_t diskio_lfl_cache_read(uint8_t file,uint32_t at,uint8_t *dst,uint16_t count);
#endif
#define V3_LFL_DIRECTORY_OFFSET 0x1000u
#define V3_LFL_DIRECTORY_BYTES (256u*7u)
static uint8_t x_file;                       /* whose extent this is */
static v3_lfl_extent x;

/* Sectors read ahead: a run of up to a track's in block $3A (others use the
 * block too, and clear sector_valid), and while a room loads
 * (v3_lfl_disk_more) three more in the actors' canvases, which are drawn afresh
 * for a new room. */
#define RUN_PAGES 18                         /* (a track) */
struct run { uint8_t disk, count; uint16_t first; uint8_t block, page; };
#ifdef LFL_MORE
#define RUNS 4
static struct run runs[RUNS];
static struct run *last, *stop;              /* the last read into; past the ones in use */
void v3_lfl_disk_more(uint8_t on)
{
  uint8_t page=0;
  struct run *r;
  if(on && stop==runs+RUNS) return;
  runs[0].block=BLK_DISK_SCRATCH;
  last=runs;
  stop=runs+1;
  if(on) stop+=RUNS-1;
  for(r=runs+1;r<runs+RUNS;++r) {
    r->disk=0;
    r->block=(uint8_t)(BLK_ACTOR_WORK+(page>>5));
    r->page=page&31;
    page+=RUN_PAGES;
  }
}
#else
static struct run runs[1];
#define last runs
#define stop (runs+1)
#endif

uint8_t v3_lfl_disk_open(v3_lfl_disk *disk)
{
  gamedisk_entry_t entry;
  if (gamedisk_entries > V3_LFL_SECTOR_OFFSET / 8u) return 0;
  gamedisk_entry(0,&entry);
  if (entry.disk != 1 || entry.length != V3_LFL_DIRECTORY_BYTES) return 0;
  if (gamedisk_load(0,BLK_DISK_DIR,V3_LFL_DIRECTORY_OFFSET) != GAMEDISK_OK) return 0;
  disk->directory_block=BLK_DISK_DIR;
  disk->directory_offset=V3_LFL_DIRECTORY_OFFSET;
#ifdef SCUMM_V4
  disk->count=8;                /* (the tables follow: v4_lec.c) */
#else
  disk->count=256;
#endif
  disk->sector_valid=0;
#ifdef LFL_MORE
  v3_lfl_disk_more(0);
#else
  runs[0].block=BLK_DISK_SCRATCH;
#endif
  x_file=0xFF;
  return 1;
}
/* (7 bytes on the disk as the struct has them: disk, first sector and length,
 * high bytes first) */
static uint8_t v3_lfl_disk_entry(v3_lfl_disk *disk,uint8_t file,v3_lfl_extent *extent)
{
  uint8_t saved;
  if (file>=disk->count) return 0;
  saved=MAP_MMU(SLOT_DATA0) & 0x3F;
  MAP_MMU(SLOT_DATA0)=disk->directory_block;
  fastcopy(extent,(const uint8_t *)0x8000+disk->directory_offset+(uint16_t)file*7,7);
  MAP_MMU(SLOT_DATA0)=saved;
  return extent->disk && extent->first_sector;
}
uint8_t v3_lfl_disk_length(void *context, uint8_t file, uint32_t *length)
{
  v3_lfl_disk *disk=(v3_lfl_disk *)context;
  v3_lfl_extent entry;
  if(!v3_lfl_disk_entry(disk,file,&entry)) return 0;
  *length=entry.length;
  return 1;
}
/* ---- the reader -------------------------------------------------------------
 * A room change makes hundreds of reads of a few bytes to 64, so nothing is
 * worked out twice: the file's extent (and the sampler's cuts) are kept, and the
 * sectors already in memory are looked for first. */
#ifdef LFL_SPAN
/* File 1 is cut over several disks: entries 6 and 7 give the byte of it from
 * which each further disk takes over, from the given sector (the sector the
 * cut falls in is on both disks); entry 5, up to which byte of it, with all of
 * 000.LFL, is on every disk at the same sectors (the menu's rooms). */
static struct { uint8_t disk, low; uint16_t at, first; } cut[3];

static void read_cuts(v3_lfl_disk *disk)
{
  uint8_t i;
  for(i=0;i<3;++i) {
    if(!v3_lfl_disk_entry(disk,(uint8_t)(5+i),&x)) x.disk=0;
    cut[i].disk=x.disk;
    cut[i].low=(uint8_t)x.length;
    cut[i].at=(uint16_t)(x.length>>8);
    cut[i].first=x.first_sector;
  }
}
static uint8_t before(uint16_t sector, uint8_t pos, uint8_t i)
{
  return sector<cut[i].at || (sector==cut[i].at && pos<cut[i].low);
}
#endif

/* `count` bytes from `at` of a file, to dst; or, with a block, to dst bytes into
 * it (and on into the next ones: MMU slot 5 is borrowed). */
static uint8_t read_to(v3_lfl_disk *disk, uint8_t file, uint32_t at,
                       uint8_t *dst, uint16_t count, uint8_t block)
{
  uint8_t saved, saved5, pos, want, k, i;
  uint16_t rel, phys, n;
  struct run *r;
  if(file!=x_file) {
    x_file=0xFF;
#ifdef LFL_SPAN
    if(!cut[0].at) read_cuts(disk);
#endif
    if(!v3_lfl_disk_entry(disk,file,&x)) return 0;
    x_file=file;
  }
  if(at>x.length || (uint32_t)count>x.length-at) return 0;
  rel=(uint16_t)(at>>8);
  pos=(uint8_t)at;
  if(!disk->sector_valid) runs[0].disk=0;
  while(count) {
    phys=x.first_sector+rel;
    want=x.disk;
#ifdef LFL_SPAN
    if(!file || (file==1 && before(rel,pos,0))) {
      /* (whichever disk is in; the last one read, if that is the save disk) */
      want=gamedisk_current;
      if((uint8_t)(want-1)>=gamedisk_count) want=disk->sector_disk;
    }
    else if(file==1) for(i=1;i<3;++i) {
      if(cut[i].disk && !before(rel,pos,i)) {
        want=cut[i].disk;
        phys=cut[i].first+(rel-cut[i].at);
      }
    }
#endif
    for(r=runs;r<stop;++r) {
      if(r->disk==want && (uint16_t)(phys-r->first)<r->count) break;
    }
    if(r==stop) {
      /* Read it, and the rest of its track if the reads are going on in order
       * or a room is loading; but with music only it, as the interrupts stay
       * off for the whole run (it joins the last run if it follows it). */
      r=last;
      n=r->first+r->count;
      k=1;
      if(!sound_music_on && (stop!=runs+1 || pos+count>256 || (r->disk==want && phys==n))) k=RUN_PAGES;
      if(k!=1 || r->disk!=want || phys!=n || r->count>=RUN_PAGES) {
#ifdef LFL_MORE
        if(++r==stop) r=runs;
        last=r;
#endif
        r->count=0;
        r->first=phys;
      }
      r->disk=0;
      n=(uint16_t)(uint8_t)(r->page+r->count)<<8;
      k=gamedisk_lfl_run(want,phys,k,(uint8_t)(r->block+(uint8_t)(n>>13)),n&0x1fffu);
      if(!k) return 0;
      r->count+=k;
      r->disk=want;
      disk->sector_disk=want;
      disk->sector_valid=1;
    }
    n=((uint16_t)(uint8_t)(r->page+(uint8_t)(phys-r->first))<<8)+pos;
    saved=MAP_MMU(SLOT_DATA0) & 0x3F;
    saved5=MAP_MMU(SLOT_DATA1) & 0x3F;
    MAP_MMU(SLOT_DATA0)=(uint8_t)(r->block+(uint8_t)(n>>13));
    phys=(n&0x1fffu)+0x8000u;                /* the source */
    n=256u-pos;
    if(n>count) n=count;
    rel+=(pos+n)>>8;
    pos+=(uint8_t)n;
    if(block) {
      if((uint16_t)dst+n>0x2000u) {
        uint16_t part=0x2000u-(uint16_t)dst;
        if(part) {
          MAP_MMU(SLOT_DATA1)=block;
          lfl_copy(dst+0xA000u,(const uint8_t *)phys,part,KEY);
        }
        phys+=part; count-=part; n-=part; dst=0; ++block;
      }
      MAP_MMU(SLOT_DATA1)=block;
      lfl_copy(dst+0xA000u,(const uint8_t *)phys,n,KEY);
    }
    else lfl_copy(dst,(const uint8_t *)phys,n,KEY);
    MAP_MMU(SLOT_DATA0)=saved;
    MAP_MMU(SLOT_DATA1)=saved5;
    dst+=n; count-=n;
  }
  return 1;
}

uint8_t v3_lfl_disk_read(void *context, uint8_t file, uint32_t at,
                          uint8_t *dst, uint16_t count)
{
#if defined(SCUMM_V3_FULLHEIGHT) && !defined(SCUMM_V4)    /* (v4: no resource cache) */
  uint16_t cached=diskio_lfl_cache_read(file,at,dst,count);
  if(cached==count) return 1;
  at+=cached;dst+=cached;count-=cached;
#endif
  return read_to((v3_lfl_disk *)context,file,at,dst,count,0);
}

/* The same, to `offset` in a block and on into the next ones (not from slots 4
 * and 5's own use). */
uint8_t v3_lfl_disk_copy(v3_lfl_disk *disk, uint8_t file, uint32_t at,
                         uint8_t block, uint16_t offset, uint16_t count)
{
#if defined(SCUMM_V3_FULLHEIGHT) && !defined(SCUMM_V4)
  /* the part of it that is in the resource cache */
  while(count) {
    uint8_t saved=MAP_MMU(SLOT_DATA1) & 0x3F;
    uint16_t n=0x2000u-offset;
    if(n>count) n=count;
    MAP_MMU(SLOT_DATA1)=block;
    n=diskio_lfl_cache_read(file,at,(uint8_t *)0xA000+offset,n);
    MAP_MMU(SLOT_DATA1)=saved;
    if(!n) break;
    at+=n;
    count-=n;
    offset+=n;
    if(offset==0x2000u) { offset=0; ++block; }
  }
#endif
  return read_to(disk,file,at,(uint8_t *)offset,count,block);
}
