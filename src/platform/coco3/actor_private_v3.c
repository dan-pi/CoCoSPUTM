/* v3 actor working state: bank 2 only (the per-level scratch is in
 * actor_level_v3.c, in fixed data). Public actor state stays fixed. */
#include "actor_private_v3.h"
uint8_t cel_arrays_cur_actor;
uint8_t *cel_level_animation, *cel_level_first_cmd_offs, *cel_level_num_cmd_offs;
uint16_t *cel_level_cmd_offs;
walk_v3_t walk_v3[MAX_LOCAL_ACTORS];
uint8_t cached_order[MAX_LOCAL_ACTORS], cached_count;
int16_t cached_y[MAX_LOCAL_ACTORS];
