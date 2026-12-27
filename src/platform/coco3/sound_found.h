/* What probe_ovl.c found, for sound.c (the v3 and v4 games). */
#pragma once
struct sound_found {
  uint8_t fm;                      /* a SuperSprite FM+ */
  uint8_t ssc, ssc_sel;            /* a Speech/Sound Cartridge, and $FF7F for it */
  uint8_t opl, opl_mpi;            /* an OPL2/3, and $FF7F for it (0: as it is) */
};
