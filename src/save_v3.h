/* SPUTM-CoCo - what the v3 saved games and script_v3_save.c share with vm.c
 * (the file layout: the 7-byte magic, a version byte, the name the script
 * gave the game in 16 bytes, then the VM's state). */
#ifndef SAVE_V3_H
#define SAVE_V3_H

#define SAVE_V3_MAGIC   {'M', '6', '5', 'M', 'C', 'M', 'P'}
#define SAVE_V3_VERSION 3
#define SAVE_NAME_LEN   16

#endif
