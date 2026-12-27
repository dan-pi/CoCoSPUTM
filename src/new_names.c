/* SPUTM-CoCo - the object names scripts have set; a file of its own so that
 * its bss can live in vm.c's code bank (the fixed data window is full). */
#include <stdint.h>
#include "new_names.h"

#ifndef GAME_MONKEY
new_name_t new_names[NEW_NAMES];
#endif
