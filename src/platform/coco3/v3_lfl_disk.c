#include "v3_lfl_disk.h"
#include "gamedisk.h"
#include "map.h"
#include "memmap.h"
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
  return extent->disk>=2 && extent->first_sector!=0 && extent->length!=0;
}
#define V3_LFL_SECTOR_OFFSET 0x0f00u
#define V3_LFL_TRACK_BLOCK 0x37
#define V3_LFL_TRACK_SECTORS 18
#if defined(SCUMM_V3_FULLHEIGHT) && defined(SCUMM_V3_NATIVE_LFL)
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
  disk->count=256;
  disk->sector_valid=0;
  return 1;
}
static uint8_t v3_lfl_disk_entry(v3_lfl_disk *disk,uint8_t file,v3_lfl_extent *extent)
{
  uint8_t saved, data[7], i;
  uint16_t at;
  if (file>=disk->count || disk->directory_offset>0x2000u-256u*7u) return 0;
  at=disk->directory_offset+(uint16_t)file*7;
  saved=MAP_MMU(SLOT_DATA0);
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
  uint32_t sector;
  if(!v3_lfl_disk_entry(disk,file,&value)) return 0;
  if(at>entry->length || (uint32_t)count>entry->length-at) return 0;
  if(!count) return 1;
#if defined(SCUMM_V3_FULLHEIGHT) && defined(SCUMM_V3_NATIVE_LFL)
  {
    uint16_t cached=diskio_lfl_cache_read(file,at,dst,count);
    at+=cached;dst+=cached;count-=cached;
    if(!count) return 1;
  }
#endif
  /* No wrap in first sector plus the final requested sector. */
  sector=(uint32_t)entry->first_sector+((at+count-1) >> 8);
  if(sector>0xffffUL) return 0;
  while(count) {
    uint16_t pos=(uint16_t)(at & 255), n=256-pos, i;
    if(n>count)n=count;
    sector=(uint32_t)entry->first_sector+(at >> 8);
#if defined(SCUMM_V3_FULLHEIGHT) && defined(SCUMM_V3_NATIVE_LFL)
    {
      uint16_t track=(uint16_t)sector/V3_LFL_TRACK_SECTORS;
      if(!disk->sector_valid || disk->sector_disk!=entry->disk || disk->sector_number!=track) {
        disk->sector_valid=0;
        if(!gamedisk_lfl_track(entry->disk,track*V3_LFL_TRACK_SECTORS,V3_LFL_TRACK_BLOCK)) return 0;
        disk->sector_disk=entry->disk;disk->sector_number=track;disk->sector_valid=1;
      }
      saved=MAP_MMU(SLOT_DATA0);MAP_MMU(SLOT_DATA0)=V3_LFL_TRACK_BLOCK;
      pos+=(uint16_t)((uint16_t)sector%V3_LFL_TRACK_SECTORS)*256;
      for(i=0;i<n;++i) dst[i]=V3_LFL_SCRATCH_READ(pos+i)^0xff;
    }
#else
    if(!disk->sector_valid || disk->sector_disk!=entry->disk ||
       disk->sector_number!=(uint16_t)sector) {
      disk->sector_valid=0;
      if(!gamedisk_lfl_sector(entry->disk,(uint16_t)sector,
                               BLK_DISK_DIR,V3_LFL_SECTOR_OFFSET)) return 0;
      disk->sector_disk=entry->disk;
      disk->sector_number=(uint16_t)sector;
      disk->sector_valid=1;
    }
    saved=MAP_MMU(SLOT_DATA0);MAP_MMU(SLOT_DATA0)=BLK_DISK_DIR;
    for(i=0;i<n;++i) dst[i]=V3_LFL_SCRATCH_READ(V3_LFL_SECTOR_OFFSET+pos+i)^0xff;
#endif
    MAP_MMU(SLOT_DATA0)=saved;
    at+=n; dst+=n; count-=n;
  }
  return 1;
}
