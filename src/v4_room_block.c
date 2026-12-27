/* SPUTM-CoCo - where a block of the current v4 room is. Its own file, called
 * from the script interpreter, whose code bank has no room for it.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <stdint.h>
#include "vm.h"
#include "map.h"
#include "memory.h"
#include "util.h"
#include "resource.h"
#include "platform.h"
#include "v4_room.h"
/* A block of the current room, from the room's start (0: none).  The room is
 * mapped 256 bytes at a time: a block header may be anywhere in it. */
#define V4_AT(o) (map_ds_resource((uint8_t)(room_res_slot + MSB(o))),        \
                  (const uint8_t *)NEAR_U8_PTR(RES_MAPPED) + LSB(o))
uint16_t v4_room_block(char t0, char t1, int16_t id)
{
  SAVE_DS_AUTO_RESTORE
  uint16_t size;
  const uint8_t *room = V4_AT((uint16_t)0);
  size = (uint16_t)(room[1] | ((uint16_t)room[0] << 8));
  /* (the blocks follow the header and the two object tables) */
  V4_FIND_BLOCK_BODY(size, (uint16_t)(29 + (uint16_t)room[20] * 4))
}
