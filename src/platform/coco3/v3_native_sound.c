/* Native v3: a sound resource straight from the original LFL files. */
#include <stdint.h>
#include "memmap.h"
#include "map.h"
#include "v3_lfl_disk.h"
#include "v3_lfl_locate.h"
#include "v3_lfl_index.h"
#include "diskio.h"

extern v3_lfl_disk native_lfl_disk;
extern uint16_t native_tables_size;

/* Sound `id` from the original LFL files into `max` blocks from `block`;
 * its length, 0 if there is no such sound or it does not fit. */
uint16_t diskio_native_sound(uint8_t id, uint8_t block, uint8_t max)
{
  uint8_t scratch[64], file, saved, found, b;
  uint16_t offset, i;
  uint32_t done;
  v3_lfl_location loc;
  saved=MAP_MMU(SLOT_DATA0);
  MAP_MMU(SLOT_DATA0)=BLK_DISK_DIR;
  found=v3_lfl_tables_find((const uint8_t *)0x9700,native_tables_size,V3_LFL_SOUND,id,&file,&offset);
  MAP_MMU(SLOT_DATA0)=saved;
  if (!found || !v3_lfl_locate_offset(file,offset,&native_lfl_disk,
                                      v3_lfl_disk_read,v3_lfl_disk_length,&loc)) return 0;
  if (!loc.length || loc.length > (uint16_t)max*0x2000u + (block + max == BLK_SOUND_AREA + BLK_SOUND_COUNT ? SOUND_SPILL : 0u)) return 0;
  for (done=0; done<loc.length; done+=sizeof scratch) {
    uint16_t n=loc.length-(uint16_t)done;
    if (n>sizeof scratch) n=sizeof scratch;
    if (!v3_lfl_disk_read(&native_lfl_disk,loc.file,(uint32_t)loc.offset+done,scratch,n)) return 0;
    b=block+(uint8_t)((uint16_t)done>>13);
    saved=MAP_MMU(SLOT_DATA0);
    MAP_MMU(SLOT_DATA0)=b;
    for (i=0; i<n; ++i) ((uint8_t *)0x8000)[((uint16_t)done&0x1fff)+i]=scratch[i];
    MAP_MMU(SLOT_DATA0)=saved;
  }
  return loc.length;
}
