/* SPUTM-CoCo - the C64 games' sound driver on an xSID (sid_player.c)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef SPUTM_SID_PLAYER_H
#define SPUTM_SID_PLAYER_H

#include <stdint.h>

extern uint8_t psid_blob_block;   /* first block of the C64 sounds, 0 = none */
extern uint8_t psid_music_timer;

void psid_init(void);             /* the SID silent, the driver reset */
uint8_t psid_has(uint8_t id);     /* the C64 data has sound id */
void psid_start(uint8_t id);
void psid_stop(uint8_t id);
void psid_stop_music(void);
void psid_stop_all(void);
uint8_t psid_playing(uint8_t id);
uint8_t psid_music_playing(void);
void psid_tick(void);             /* from the 60 Hz interrupt */

#endif
