/* SPUTM-CoCo - v3 script helpers kept out of bank 1 (script.c), which is
 * full: the actor under a pixel (getActorFromPos) and a room object's
 * walk-to point (getObjectXYPos). Built only for the v3 games (bank 4).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <stdint.h>
#include "actor.h"
#include "map.h"
#include "vm.h"
#include "objects_v3.h"

/* ScummVM getActorFromPos: the actor drawn over the pixel (x, y), the ego
 * too, but not the untouchable (class 32). */
uint8_t actor_find_v3(int16_t x, int16_t y)
{
  uint8_t x8 = (uint8_t)(x >> 3), y2 = (uint8_t)(y >> 1);
  for (uint8_t local_id = 0; local_id < MAX_LOCAL_ACTORS; ++local_id) {
    uint8_t id = local_actors.global_id[local_id];
    if (id == 0xff || v3_obj_class(id, 32)) continue;
    if (local_actors.bounding_box_width[local_id] &&
        (uint8_t)(x8 - local_actors.bounding_box_x[local_id]) < local_actors.bounding_box_width[local_id] &&
        (uint8_t)(y2 - local_actors.bounding_box_y[local_id]) <= local_actors.bounding_box_height[local_id])
      return id;
  }
  return 0;
}

/* A room object's walk-to point in pixels and its direction (ScummVM
 * getObjectXYPos); 0 when the object is not in the room. */
uint8_t vm_get_object_walk_v3(uint16_t id, int16_t *x, int16_t *y, uint8_t *dir)
{
  SAVE_DS_AUTO_RESTORE
  struct object_code *obj_hdr = vm_get_room_object_hdr(id);
  if (!obj_hdr) {
    return 0;
  }
  *x = OBJ_WALK_X(obj_hdr);
  *y = OBJ_WALK_Y(obj_hdr);
  *dir = obj_hdr->height_and_actor_dir & 3;
  return 1;
}
