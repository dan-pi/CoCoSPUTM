/* v3 actor working state: bank 2 only. Public actor state stays fixed. */
#include "actor_private_v3.h"
uint8_t cel_arrays_cur_actor;
uint8_t *cel_level_animation, *cel_level_first_cmd_offs, *cel_level_num_cmd_offs;
uint16_t *cel_level_cmd_offs;
uint16_t cel_stopped[MAX_LOCAL_ACTORS], cel_anim_counter[MAX_LOCAL_ACTORS];
uint16_t level_pos_x[CEL_LEVELS];
int16_t level_pos_y[CEL_LEVELS];
uint8_t level_phase_x[CEL_LEVELS], level_phase_y[CEL_LEVELS];
struct costume_cel *cel_data[CEL_LEVELS];
walk_v3_t walk_v3[MAX_LOCAL_ACTORS];
uint8_t cached_order[MAX_LOCAL_ACTORS], cached_count;
int16_t cached_y[MAX_LOCAL_ACTORS];
