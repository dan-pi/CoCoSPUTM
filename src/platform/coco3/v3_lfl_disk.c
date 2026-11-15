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
uint8_t v3_lfl_disk_length(void *context, uint8_t file, uint32_t *length)
{
  v3_lfl_disk *disk=(v3_lfl_disk *)context;
  v3_lfl_extent entry;
  if(file>=disk->count || !v3_lfl_extent_decode(disk->directory+(uint16_t)file*7,&entry) || !entry.disk) return 0;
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
  if(file>=disk->count || !v3_lfl_extent_decode(disk->directory+(uint16_t)file*7,&value) || !value.disk) return 0;
  if(at>entry->length || (uint32_t)count>entry->length-at) return 0;
  if(!count) return 1;
  /* No wrap in first sector plus the final requested sector. */
  sector=(uint32_t)entry->first_sector+((at+count-1) >> 8);
  if(sector>0xffffUL) return 0;
  while(count) {
    uint16_t pos=(uint16_t)(at & 255), n=256-pos, i;
    if(n>count)n=count;
    sector=(uint32_t)entry->first_sector+(at >> 8);
    if(!gamedisk_lfl_sector(entry->disk,(uint16_t)sector,BLK_DISK_SCRATCH,0)) return 0;
    saved=MAP_MMU(SLOT_DATA0);
    MAP_MMU(SLOT_DATA0)=BLK_DISK_SCRATCH;
    for(i=0;i<n;++i) dst[i]=V3_LFL_SCRATCH_READ(pos+i)^0xff;
    MAP_MMU(SLOT_DATA0)=saved;
    at+=n; dst+=n; count-=n;
  }
  return 1;
}
