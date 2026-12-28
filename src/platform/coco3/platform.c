/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* CoCo 3 platform layer
 */

#include "platform.h"
#include "palette.h"
#include <cmoc.h>

volatile uint8_t jiffies;
void (*platform_frame_hook)(void);

/* The GIME's $FF90-$FF9F registers are write-only: reading them returns
 * junk (on real hardware and in MAME), so never read-modify-write them.
 * INIT0 is changed after startup (vsync IRQ, sound FIRQ), so every change
 * goes through this copy. */
uint8_t gime_init0;

static const uint8_t room_palette[16] = {
  PAL_RGB_BLACK,       PAL_RGB_BLUE,         PAL_RGB_GREEN,       PAL_RGB_CYAN,
  PAL_RGB_RED,         PAL_RGB_MAGENTA,      PAL_RGB_BROWN,       PAL_RGB_LIGHT_GREY,
  PAL_RGB_DARK_GREY,   PAL_RGB_LIGHT_BLUE,   PAL_RGB_LIGHT_GREEN, PAL_RGB_LIGHT_CYAN,
  PAL_RGB_LIGHT_RED,   PAL_RGB_LIGHT_MAGENTA, PAL_RGB_YELLOW,     PAL_RGB_WHITE
};

/* The same 16 colours for a composite monitor or TV: the GIME's composite
 * codes (bits 5-4 brightness, 3-0 hue; hue 0 grey), from Extended BASIC's
 * own CMP palette where it has the colour (green $12, yellow $24, blue
 * $0B, red $07, cyan $1F, magenta $09, orange $26), the rest by brightness
 * from those. Approximate, as composite colour is. */
static const uint8_t cmp_palette[16] = {
  0x00, 0x0B, 0x12, 0x1F,                 /* black, blue, green, cyan */
  0x07, 0x09, 0x16, 0x20,                 /* red, magenta, brown, light grey */
  0x10, 0x1B, 0x22, 0x2F,                 /* dark grey, light blue, light green, light cyan */
  0x17, 0x19, 0x24, 0x30                  /* light red, light magenta, yellow, white */
};

uint8_t platform_keep_map;
uint8_t video_composite;       /* 1: the composite palette (ALT switches) */
uint8_t pal_src[16];    /* the default colour each register shows */

static void set_colour(uint8_t i)
{
  GIME_PALETTE(i) = (video_composite ? cmp_palette : room_palette)[pal_src[i]];
}

/* Room colour dst_idx shows the default colour src_idx (the GIME has one
 * palette, so actors and text in that colour change with it). */
void platform_room_colour(uint8_t dst_idx, uint8_t src_idx)
{
  pal_src[dst_idx & 15] = src_idx & 15;
  set_colour(dst_idx & 15);
}
void platform_reset_colours(void)
{
  uint8_t i;
  for (i = 0; i < 16; ++i) {
    pal_src[i] = i;
    set_colour(i);
  }
}

/* RGB monitor <-> composite: every register again in the other palette. */
void platform_toggle_composite(void)
{
  uint8_t i;
  video_composite ^= 1;
  for (i = 0; i < 16; ++i) {
    set_colour(i);
  }
}

uint8_t cpu_is_6309;           /* 1 on a Hitachi 6309 (in native mode) */
uint8_t cpu_probe;
uint8_t video_50hz;            /* 1 on a PAL CoCo 3: 50 frames a second */

/* 1 if a frame is longer than 289 scan lines: 262 or 263 on NTSC, 312 on PAL.
 * The GIME's timer, counting lines, is started at one vertical sync (PIA0's CB1
 * flag, cleared by reading its data port) and has run out by the next, or not.
 * (Not a count of horizontal syncs: a PAL machine may leave 50 of them out.)
 * With interrupts masked; 0 if no vertical sync comes. In assembly: CMOC drops
 * a register's read if its value isn't used and another read follows. */
static asm uint8_t long_frame(void)
{
  asm {
        lda     #$20                    ; the timer's flag, to be read here
        sta     $FF92
        ldx     #0                      ; (gives up after 65,536 turns)
        lda     $FF02
lf_1    lda     $FF03
        bmi     lf_vs
        leax    1,x
        bne     lf_1
        bra     lf_no
lf_vs   lda     $FF02
        ldd     #287                    ; and one or two, by the GIME's year
        stb     $FF95                   ; the high byte's write starts it
        sta     $FF94
        lda     $FF92
lf_2    lda     $FF03
        bmi     lf_end
        leax    1,x
        bne     lf_2
lf_end  ldb     $FF92
        andb    #$20
        beq     lf_out
        ldb     #1
        bra     lf_out
lf_no   clrb
lf_out  clr     $FF94
        clr     $FF95
        clr     $FF92
  }
}

void platform_init(void)
{
  asm { orcc #$50 }          /* mask IRQ and FIRQ */

/* Hitachi 6309 or Motorola 6809? $10 $4F is CLRD on a 6309 and CLRA on a
   * 6809 (which ignores the prefix), so B tells. On a 6309, native mode
   * (LDMD #1): most instructions take fewer cycles; IRQ and NMI stack W as
   * well (the handlers don't look). Bytes, because CMOC assembles its C for
   * the 6809. */
  asm {
        ldd     #$FFFF
        fcb     $10,$4F
        stb     _cpu_probe
  }
  cpu_is_6309 = cpu_probe == 0;
  if (cpu_is_6309) {
    asm { fcb $11,$3D,$01 }
  }

  SAM_FAST = 0;
  SAM_ALLRAM = 0;

  /* Disk BASIC switches the drive motor off from its own IRQ a few seconds
   * after a load. That IRQ is about to be replaced, so do it now. */
  FDC_DRVSEL = 0x00;

  /* Silence every PIA interrupt source; reading the data port clears the
   * pending flag. */
  PIA0_CA &= ~PIA_C_IRQ_EN;
  PIA0_CB &= ~PIA_C_IRQ_EN;
  PIA1_CA &= ~PIA_C_IRQ_EN;
  PIA1_CB &= ~PIA_C_IRQ_EN;
  asm {                      /* (their flags: CMOC would only do the last) */
        lda     $FF00
        lda     $FF02
        lda     $FF20
        lda     $FF22
  }

  /* Task 0 = Disk BASIC's map. Writing the slot we are running from with
   * its current value is harmless. The engine, started by its loader with
   * its own blocks in place, keeps the map it has. */
  if (!platform_keep_map) {
  mmu_map(0, BLK_BOOT_SLOT0);
  mmu_map(1, BLK_BOOT_SLOT1);
  mmu_map(2, BLK_BOOT_SLOT2);
  mmu_map(3, BLK_BOOT_SLOT3);
  mmu_map(4, BLK_BOOT_SLOT4);
  mmu_map(5, BLK_BOOT_SLOT5);
  mmu_map(6, BLK_BOOT_SLOT6);
  mmu_map(7, BLK_BOOT_SLOT7);
  }

  gime_init0 = INIT0_MMUEN | INIT0_MC3 | INIT0_MC2;
  GIME_INIT0   = gime_init0;
  GIME_INIT1   = 0x00;       /* task 0, slow timer source */
  GIME_IRQENR  = 0x00;
  GIME_FIRQENR = 0x00;
  video_50hz = long_frame();
  asm {                      /* ack anything pending */
        lda     $FF92
        lda     $FF93
  }
}

interrupt void platform_irq(void)
{
  if (GIME_IRQENR & GIME_IRQ_VBORD) {  /* reading also acknowledges */
    ++jiffies;
    if (platform_frame_hook) {
      /* Drawing can borrow the code window for strips/canvases. The
       * sound thunk returns to bank_current, not necessarily these two
       * blocks (nor a consecutive pair). Keep the actual interrupted
       * map on this IRQ's stack. Sound saves/restores slots 4-6 itself.
       * IRQ stays masked here; the always-mapped sample FIRQ may run. */
      uint8_t save1 = GIME_MMU(1) & 0x3F;
      uint8_t save2 = GIME_MMU(2) & 0x3F;
      platform_frame_hook();
      GIME_MMU(1) = save1;
      GIME_MMU(2) = save2;
    }
  }
}

void platform_start_timer(void)
{
  uint8_t *vec = (uint8_t *)VEC_IRQ;
  vec[0] = 0x7E;                           /* JMP extended */
  *(void **)(vec + 1) = (void *)platform_irq;

  gime_init0 |= INIT0_IEN;
  GIME_INIT0 = gime_init0;
  GIME_IRQENR = GIME_IRQ_VBORD;
  (void)GIME_IRQENR;
#if SPLIT_SCROLL
  /* The split scroll's timer FIRQ: unmasked from the start (no source is
   * on until split_arm or the sound asks for one). */
  asm { andcc #$AF }
#else
  asm { andcc #$EF }                       /* unmask IRQ */
#endif
}

void platform_wait_vsync(void)
{
  uint8_t start = jiffies;
  while (jiffies == start) {
  }
}

void mmu_copy_block(uint8_t dst_block, uint8_t src_block)
{
  uint8_t save0 = mmu_current(SLOT_DATA0);
  uint8_t save1 = mmu_current(SLOT_DATA1);
  mmu_map(SLOT_DATA0, dst_block);
  mmu_map(SLOT_DATA1, src_block);
  memcpy((void *)DATA_WINDOW_ADDR, (void *)(DATA_WINDOW_ADDR + 0x2000), 0x2000);
  mmu_map(SLOT_DATA0, save0);
  mmu_map(SLOT_DATA1, save1);
}

void mmu_fill_block(uint8_t block, uint8_t value)
{
  uint8_t save0 = mmu_current(SLOT_DATA0);
  mmu_map(SLOT_DATA0, block);
  memset((void *)DATA_WINDOW_ADDR, value, 0x2000);
  mmu_map(SLOT_DATA0, save0);
}

void video_init(uint8_t screen_block)
{
  uint8_t i;
  uint16_t addr8 = (uint16_t)(((uint16_t)screen_block << 10));   /* (block * 8192) / 8 */

  for (i = 0; i < 16; ++i) {
    pal_src[i] = i;
    set_colour(i);
  }
  /* Bit 3 keeps a 50 Hz machine at 50 Hz; the frame hook then counts 6 ticks
   * in 5 frames. */
  GIME_VMODE   = video_50hz ? (VMODE_GRAPHICS | 0x08) : VMODE_GRAPHICS;
  GIME_VRES    = VRES_320x200x16;
  GIME_BORDER  = PAL_RGB_BLACK;
  GIME_VSCROLL = 0;
  GIME_HOFF    = 0x80;     /* 256-byte rows: a 512-pixel virtual screen */
  GIME_VOFF_HI = (uint8_t)(addr8 >> 8);
  GIME_VOFF_LO = (uint8_t)addr8;
}

/* video_row and video_fill_rect: video_coco.c (in a bank in the engine) */
#ifndef SPUTM_BANKLINK
#include "video_coco.c"
#endif

