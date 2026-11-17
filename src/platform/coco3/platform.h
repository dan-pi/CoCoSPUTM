/* SPUTM-CoCo - CoCo 3 platform layer
 *
 * Machine setup, MMU helpers, vsync timer and raw video access. This is the
 * CoCo 3 replacement for MEGASPUTM's init.c, map.s and irq.c.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef SPUTM_PLATFORM_H
#define SPUTM_PLATFORM_H

#include "stdint.h"
#include "gime.h"
#include "memmap.h"

/* Current value of the write-only GIME INIT0 register; change it here and
 * then write it to GIME_INIT0. */
extern uint8_t gime_init0;

/* Counter bumped by the 60 Hz vertical border interrupt. */
extern volatile uint8_t jiffies;

/* Called from the vsync interrupt after jiffies is bumped, when set (for
 * example input_update). Runs with interrupts masked; must not change the
 * MMU mapping. */
extern void (*platform_frame_hook)(void);

/* Take over the machine: interrupts off, 1.79 MHz, all-RAM, GIME in CoCo 3
 * mode with the MMU on and task 0 equal to Disk BASIC's map (unless
 * platform_keep_map is set: the engine keeps the map its loader set up). */
extern uint8_t platform_keep_map;
void platform_init(void);

/* 1 when the CPU is a Hitachi 6309 (platform_init has put it in native
 * mode and the assembly routines use its instructions), 0 on a 6809. */
extern uint8_t cpu_is_6309;
extern uint8_t video_composite;       /* the composite palette in use */
void platform_toggle_composite(void);  /* RGB <-> composite (ALT) */
extern uint8_t video_50hz;            /* a PAL CoCo 3: 50 frames a second */
extern uint16_t video_lines;          /* scan lines a frame, as counted */

/* Install the vsync handler and enable the GIME vertical border IRQ. */
void platform_start_timer(void);

/* Busy-wait until the next vsync interrupt. */
void platform_wait_vsync(void);

/* Map a physical block into a CPU slot. */
#define mmu_map(slot, block) (GIME_MMU(slot) = (uint8_t)(block))

/* Block currently mapped into a slot. The MMU registers read back, but only
 * bits 0-5 are defined. */
#define mmu_current(slot) (GIME_MMU(slot) & 0x3F)

/* Copy one 8K physical block to another. Borrows data window slots 4-5
 * and restores them. */
void mmu_copy_block(uint8_t dst_block, uint8_t src_block);

/* Fill one 8K physical block with a byte value. Borrows slot 4 and
 * restores it. */
void mmu_fill_block(uint8_t block, uint8_t value);

/* ---- Video ---------------------------------------------------------- */

void platform_room_colour(uint8_t dst_idx, uint8_t src_idx);
void platform_reset_colours(void);

/* Set 320x200x16, load the room palette, show the screen starting at block. */
void video_init(uint8_t screen_block);

/* Map the screen row into the data window and return a pointer to it.
 * Slots 4 and 5 are both mapped, so a whole row is always addressable even
 * when it crosses an 8K block boundary. Leaves slots 4-5 changed: save
 * and restore them around a run of video_row calls (video_fill_rect and
 * the cursor do). */
uint8_t *video_row(uint8_t screen_block, uint16_t y);

/* Fill a rectangle; x and w are in pixels and must be even. Leaves the
 * data window as it found it. */
void video_fill_rect(uint8_t screen_block, uint16_t x, uint16_t y,
                     uint16_t w, uint16_t h, uint8_t colour);

#endif
