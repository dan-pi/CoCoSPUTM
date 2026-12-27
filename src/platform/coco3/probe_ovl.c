/* SPUTM-CoCo - the v3 and v4 games' look for sound chips (sound_probe.h), once
 * at start-up. It is in the MT-32's driver (DRV_MT32.BIN, the smallest, at
 * +12), which is loaded for it before the driver for what was found, to leave
 * code bank 4 its thousand bytes.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */
#include <stdint.h>
#include "sound_found.h"

static uint8_t ssc_sel;
#define SOUND_PROBE_OPL
#include "sound_probe.h"

/* The FM+'s and the SSC's registers are the same, so there is one or the
 * other: the SSC is looked for only without an FM+. */
void sound_probe(struct sound_found *f)
{
  f->fm = f->ssc = f->ssc_sel = 0;
#if SUPERSPRITE_VM
  if (fm_detect()) {
    fm_init();
    f->fm = 1;
  }
#endif
  if (!f->fm) {
    f->ssc = ssc_find();
    f->ssc_sel = ssc_sel;
  }
  f->opl = opl_detect();
  f->opl_mpi = opl_mpi;
}
