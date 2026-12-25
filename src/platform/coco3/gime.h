/* SPUTM-CoCo - CoCo 3 GIME, PIA and SAM register definitions
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef SPUTM_GIME_H
#define SPUTM_GIME_H

#include "stdint.h"

#define REG8(addr) (*(volatile uint8_t *)(addr))

/* ---- PIAs ---------------------------------------------------------- */
#define PIA0_DA        REG8(0xFF00)  /* keyboard rows / joystick comparator  */
#define PIA0_CA        REG8(0xFF01)
#define PIA0_DB        REG8(0xFF02)  /* keyboard columns                     */
#define PIA0_CB        REG8(0xFF03)
#define PIA1_DA        REG8(0xFF20)  /* 6-bit DAC (bits 7-2)                  */
#define PIA1_CA        REG8(0xFF21)
#define PIA1_DB        REG8(0xFF22)
#define PIA1_CB        REG8(0xFF23)
#define PIA_C_IRQ_EN   0x01          /* control register: C1 interrupt enable */

/* ---- Floppy controller (WD1793 family) ------------------------------ */
#define FDC_DRVSEL     REG8(0xFF40)
#define FDC_CMD        REG8(0xFF48)
#define FDC_STATUS     REG8(0xFF48)
#define FDC_TRACK      REG8(0xFF49)
#define FDC_SECTOR     REG8(0xFF4A)
#define FDC_DATA       REG8(0xFF4B)

/* ---- GIME ----------------------------------------------------------
 * $FF90-$FF9F are write-only (apart from the IRQ/FIRQ status reads at
 * $FF92/$FF93): reads return junk, so never use |= or &= on them. The MMU
 * ($FFA0-$FFAF) reads back only bits 0-5 reliably. */
#define GIME_INIT0     REG8(0xFF90)
#define GIME_INIT1     REG8(0xFF91)
#define GIME_IRQENR    REG8(0xFF92)  /* write: enable mask, read: pending + ack */
#define GIME_FIRQENR   REG8(0xFF93)
#define GIME_TIMER_HI  REG8(0xFF94)
#define GIME_TIMER_LO  REG8(0xFF95)
#define GIME_VMODE     REG8(0xFF98)
#define GIME_VRES      REG8(0xFF99)
#define GIME_BORDER    REG8(0xFF9A)
#define GIME_VSCROLL   REG8(0xFF9C)
#define GIME_VOFF_HI   REG8(0xFF9D)  /* video start address bits 18-11 */
#define GIME_VOFF_LO   REG8(0xFF9E)  /* video start address bits 10-3  */
#define GIME_HOFF      REG8(0xFF9F)  /* bit 7 = 256-byte virtual line  */
#define GIME_MMU(slot) REG8(0xFFA0 + (slot))  /* task 0, slots 0-7 */
#define GIME_PALETTE(i) REG8(0xFFB0 + (i))

/* INIT0 bits */
#define INIT0_COCO     0x80  /* 1 = CoCo 1/2 compatible video  */
#define INIT0_MMUEN    0x40
#define INIT0_IEN      0x20  /* GIME IRQ output enable          */
#define INIT0_FEN      0x10  /* GIME FIRQ output enable         */
#define INIT0_MC3      0x08  /* $FE00-$FEFF fixed to block $3F  */
#define INIT0_MC2      0x04  /* standard SCS                    */

/* IRQ / FIRQ source bits */
#define GIME_IRQ_TIMER 0x20
#define GIME_IRQ_HBORD 0x10
#define GIME_IRQ_VBORD 0x08
#define GIME_IRQ_SER   0x04
#define GIME_IRQ_KEY   0x02
#define GIME_IRQ_CART  0x01

/* VMODE / VRES values used by the engine */
#define VMODE_GRAPHICS 0x80
#define VRES_320x200x16 0x3E /* 200 lines, 160 bytes per line, 16 colours */
#define VRES_320x225x16  0x7E

/* ---- SAM ----------------------------------------------------------- */
#define SAM_FAST       REG8(0xFFD9)  /* write: 1.79 MHz */
#define SAM_SLOW       REG8(0xFFD8)  /* write: 0.89 MHz */
#define SAM_ALLRAM     REG8(0xFFDF)  /* write: all-RAM map */

/* ---- Secondary interrupt vectors in the constant page ---------------- */
#define VEC_SWI3       0xFEEE
#define VEC_SWI2       0xFEF1
#define VEC_FIRQ       0xFEF4
#define VEC_IRQ        0xFEF7
#define VEC_SWI        0xFEFA
#define VEC_NMI        0xFEFD

#endif
