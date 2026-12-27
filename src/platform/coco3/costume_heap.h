/* Monkey Island's costume area (costume_heap.c). GPL v3 or later. */
#ifndef SPUTM_COSTUME_HEAP_H
#define SPUTM_COSTUME_HEAP_H
#include "stdint.h"
#include "resource.h"

#define COST_NONE 0xffffu

/* what cost_alloc may push out */
#define COST_FREE     0      /* nothing */
#define COST_UNLOCKED 1      /* costumes not in use or locked */
#define COST_LOCKED   2      /* costumes not in use */

void cost_init(void);
res_page_t cost_find(uint8_t id);                  /* its page, or COST_NONE */
res_page_t cost_alloc(uint8_t id, uint8_t pages, uint8_t may);
void cost_lock(uint8_t id, uint8_t on);
void cost_release_all(void);                       /* none in use or locked */
/* the locked ones, as res_get_locked_resources gives them; how many */
uint8_t cost_locked(uint16_t *list, uint8_t max);

#endif
