#include "v3_lfl_disk.h"
#include "gamedisk.h"
#include "map.h"
#include "memmap.h"
#ifdef SCUMM_V4
void fastcopy(void *dst, const void *src, uint16_t n);       /* comp_rows.asm */
#else
void fastcopy_inv(void *dst, const void *src, uint16_t n);   /* comp_rows.asm */
#endif
#ifndef V3_LFL_SCRATCH_READ
#define V3_LFL_SCRATCH_READ(at) (((const uint8_t *)0x8000)[at])
#endif
uint8_t v3_lfl_extent_decode(const uint8_t *entry, v3_lfl_extent *extent)
{
  extent->disk=entry[0];
  extent->first_sector=((uint16_t)entry[1]<<8)|entry[2];
  extent->length=((uint32_t)entry[3]<<24)|((uint32_t)entry[4]<<16)|
                 ((uint32_t)entry[5]<<8)|entry[6];
  if (!extent->disk) return extent->first_sector==0 && extent->length==0;
#ifdef LFL_SPAN                  /* (Passport: disk 1 holds files too) */
  return extent->first_sector!=0 && extent->length!=0;
#else
  return extent->disk>=2 && extent->first_sector!=0 && extent->length!=0;
#endif
}
#define V3_LFL_SECTOR_OFFSET 0x0f00u
extern uint8_t sound_music_on;
#if defined(SCUMM_V3_FULLHEIGHT) && !defined(SCUMM_V4)    /* (v4: no resource cache) */
uint16_t diskio_lfl_cache_read(uint8_t file,uint32_t at,uint8_t *dst,uint16_t count);
#endif
#define V3_LFL_DIRECTORY_OFFSET 0x1000u
#define V3_LFL_DIRECTORY_BYTES (256u*7u)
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
  return 1;
}
static uint8_t v3_lfl_disk_entry(v3_lfl_disk *disk,uint8_t file,v3_lfl_extent *extent)
{
  uint8_t saved, data[7], i;
  uint16_t at;
  if (file>=disk->count || disk->directory_offset>0x2000u-256u*7u) return 0;
  at=disk->directory_offset+(uint16_t)file*7;
  saved=MAP_MMU(SLOT_DATA0) & 0x3F;
  MAP_MMU(SLOT_DATA0)=disk->directory_block;
  for(i=0;i<7;++i)data[i]=V3_LFL_SCRATCH_READ(at+i);
  MAP_MMU(SLOT_DATA0)=saved;
  return v3_lfl_extent_decode(data,extent) && extent->disk;
}
uint8_t v3_lfl_disk_length(void *context, uint8_t file, uint32_t *length)
{
  v3_lfl_disk *disk=(v3_lfl_disk *)context;
  v3_lfl_extent entry;
  if(!v3_lfl_disk_entry(disk,file,&entry)) return 0;
  *length=entry.length;
  return 1;
}
uint8_t v3_lfl_disk_read(void *context, uint8_t file, uint32_t at,
                          uint8_t *dst, uint16_t count)
{
  v3_lfl_disk *disk=(v3_lfl_disk *)context;
  v3_lfl_extent value;
  const v3_lfl_extent *entry=&value;
  uint8_t saved;
  uint16_t sector, phys, pos;
#ifdef LFL_SPAN
  v3_lfl_extent cut;
  uint8_t first_disk, i;
#endif
  if(!v3_lfl_disk_entry(disk,file,&value)) return 0;
  if(at>entry->length || (uint32_t)count>entry->length-at) return 0;
  if(!count) return 1;
#if defined(SCUMM_V3_FULLHEIGHT) && !defined(SCUMM_V4)    /* (v4: no resource cache) */
  {
    uint16_t cached=diskio_lfl_cache_read(file,at,dst,count);
    at+=cached;dst+=cached;count-=cached;
    if(!count) return 1;
  }
#endif
  /* No wrap in first sector plus the final requested sector. */
  if((uint32_t)entry->first_sector+((at+count-1) >> 8)>0xffffUL) return 0;
  sector=entry->first_sector+(uint16_t)(at >> 8);
#ifdef LFL_SPAN
  first_disk=value.disk;
#endif
  pos=(uint16_t)at & 255;
  while(count) {
    uint16_t n=256-pos;
    uint8_t k;
    if(n>count)n=count;
    phys=sector;
#ifdef LFL_SPAN
    /* File 1 is cut over several disks: entries 6 and 7 give the byte of it
     * from which each further disk takes over, from the given sector (the
     * sector the cut falls in is on both disks). */
    value.disk=first_disk;
    /* 000.LFL and the menu's rooms, which every game uses, are on all the
     * disks at the same sectors (entry 5: up to which byte of file 1), and
     * are read from whichever disk is in (the last one read, if that is the
     * save disk). */
    if(!file || (file==1 && v3_lfl_disk_entry(disk,5,&cut) &&
                 ((uint32_t)(sector-value.first_sector)<<8)+pos<cut.length))
      value.disk=(uint8_t)(gamedisk_current-1)<gamedisk_count ?
                 gamedisk_current : disk->sector_disk;
    for(i=6;i<8;++i) {
      uint16_t from=sector-value.first_sector;
      if(file==1 && v3_lfl_disk_entry(disk,i,&cut) &&
         ((uint32_t)from<<8)+pos>=cut.length) {
        value.disk=cut.disk;
        phys=cut.first_sector+(from-(uint16_t)(cut.length>>8));
      }
    }
#endif
    if(!disk->sector_valid || disk->sector_disk!=entry->disk ||
       phys<disk->sector_number ||
       phys-disk->sector_number>=disk->sector_count) {
      uint8_t want=1;
      /* (not with music: the interrupts stay off for the whole run) */
      if(!sound_music_on &&
         ((disk->sector_valid && disk->sector_disk==entry->disk &&
           phys==disk->sector_number+disk->sector_count) || pos+count>256)) want=32;
      disk->sector_valid=0;
      k=gamedisk_lfl_run(entry->disk,phys,want,BLK_DISK_SCRATCH);
      if(!k) return 0;
      disk->sector_disk=entry->disk;
      disk->sector_number=phys;
      disk->sector_count=k;
      disk->sector_valid=1;
    }
    saved=MAP_MMU(SLOT_DATA0) & 0x3F;MAP_MMU(SLOT_DATA0)=BLK_DISK_SCRATCH;
#ifdef SCUMM_V4
    fastcopy(dst,(const uint8_t *)0x8000+((phys-disk->sector_number)<<8)+pos,n);
#else
    fastcopy_inv(dst,(const uint8_t *)0x8000+((phys-disk->sector_number)<<8)+pos,n);
#endif
    MAP_MMU(SLOT_DATA0)=saved;
#ifdef SCUMM_V4
    if (file) {                                  /* a .LEC: XOR $69 */
      uint8_t *p=dst;
      uint16_t i;
      for(i=n;i;--i,++p) *p = *p ^ 0x69;   /* (CMOC 0.1.102 miscompiles *p++ ^=) */
    }
#endif
    dst+=n; count-=n; pos=0; ++sector;
  }
  return 1;
}
