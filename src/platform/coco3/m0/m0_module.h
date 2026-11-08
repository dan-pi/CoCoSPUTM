/* SPUTM-CoCo - interface of the M0 banked test module
 *
 * A banked module is linked at $2000 and starts with a jump table, three
 * bytes (LBRA) per entry. Entry 0 is the module's init routine, which must
 * be called once after the module is loaded into its block. Callers map the
 * module's block into the code window and call through the table.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef SPUTM_M0_MODULE_H
#define SPUTM_M0_MODULE_H

#include "../platform.h"

typedef void (*module_init_fn)(void);
typedef void (*m0_draw_box_fn)(uint8_t screen_block);

#define MODULE_ENTRY(n) (CODE_WINDOW_ADDR + 3 * (n))
#define MODULE_INIT() ((module_init_fn)MODULE_ENTRY(0))()

#define M0_MODULE_DRAW_BOX(screen_block) \
  ((m0_draw_box_fn)MODULE_ENTRY(1))(screen_block)

/* Implemented in the module. */
void m0_draw_box(uint8_t screen_block);

#endif
