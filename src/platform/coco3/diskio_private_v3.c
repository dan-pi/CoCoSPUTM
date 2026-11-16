/* Cache/motor state private to v3 bank 6. */
#include <stdint.h>
#define CACHE_SLOTS 64
uint16_t pending_entry;
uint8_t  motor_ticks;
uint8_t  x_checked;
uint16_t c_entry[CACHE_SLOTS];      /* directory entry + 1, 0 = free */
uint16_t c_page[CACHE_SLOTS];
uint8_t  c_pages[CACHE_SLOTS];
uint8_t  c_next_slot;
uint16_t c_head;                    /* next free page of the ring */

#ifdef SCUMM_V3_NATIVE_LFL
#include "v3_lfl_disk.h"
#include "v3_lfl_locate.h"
v3_lfl_disk native_lfl_disk;
v3_lfl_location native_pending;
uint16_t native_tables_size;
uint8_t native_pending_kind;
#endif
