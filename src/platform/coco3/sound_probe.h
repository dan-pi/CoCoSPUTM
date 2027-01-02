/* CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* looking for the sound chips at start-up: the Speech/Sound
 * Cartridge, the SuperSprite FM+ and an OPL2/3. Included by sound.c (the v2
 * games) and by probe_ovl.c (the v3 and v4 games: in an overlay, as it runs
 * once). The includer has `ssc_sel` and, with SOUND_PROBE_OPL, `opl_mpi`.
 */

#ifndef SSC_SLOT
#define SSC_SLOT 0                      /* Multi-Pak slot 1-4; 0: look for it */
#endif

#define SSC_RESET        (*(volatile uint8_t *)0xFF7D)
#define SSC_PORT         (*(volatile uint8_t *)0xFF7E)
#define SSC_CPU_SLOW     (*(volatile uint8_t *)0xFFD8)
#define SSC_CPU_FAST     (*(volatile uint8_t *)0xFFD9)
#define SSC_DIRECT_PSG   0xAF

/* SuperSprite FM+, native jumper setting */
#define OPLL_REG         (*(volatile uint8_t *)0xFF76)
#define OPLL_DATA        (*(volatile uint8_t *)0xFF77)
#define SSG_ADDR         (*(volatile uint8_t *)0xFF7C)
#define SSG_DATA         (*(volatile uint8_t *)0xFF7D)

/* Send one byte to the cartridge, waiting while it is busy (start-up only;
 * during play the FIRQ handler feeds it). Gives up after a while, so a
 * CoCo without the cartridge doesn't hang. */
static void ssc_send(uint8_t b)
{
  uint16_t n;
  uint8_t d;
  for (n = 0; n < 4000 && !(SSC_PORT & 0x80); ++n) {
  }
  for (d = 0; d < 20; ++d) {          /* let it finish with the last byte */
  }
  SSC_PORT = b;
}

/* The stock Speech/Sound Cartridge needs the CoCo 3 at 0.89 MHz for bus I/O.
 * Keep the startup handshake at that speed; the FIRQ handler does the same
 * around each subsequent read or write during playback.
 *
 * Reset it and put it in direct sound-chip mode,
 * all channels silent. Returns 0 if it isn't there: after a reset its
 * status reads ready with bits 0-4 set; an empty cartridge port doesn't. */
static uint8_t ssc_init(void)
{
  uint16_t n;
  uint8_t status;
  SSC_CPU_SLOW = 0;
  SSC_RESET = 1;
  for (n = 0; n < 200; ++n) {
  }
  SSC_RESET = 0;
  for (n = 0; n < 3000; ++n) {        /* controller start-up */
  }
  status = SSC_PORT;
  if ((status & 0x9F) != 0x9F || (SSC_PORT & 0x9F) != 0x9F) {
    SSC_CPU_FAST = 0;
    return 0;
  }
  ssc_send(SSC_DIRECT_PSG);
  ssc_send(7);                        /* mixer: everything off */
  ssc_send(0xFF);
  ssc_send(8);
  ssc_send(0);
  ssc_send(9);
  ssc_send(0);
  ssc_send(10);
  ssc_send(0);
  SSC_CPU_FAST = 0;
  return 1;
}

#if SUPERSPRITE_VM
/* The SuperSprite's YM2149 keeps what is written to its registers; nothing
 * else answers at $FF7C/$FF7D like that. Both test values keep bit 0 clear:
 * on a Speech/Sound Cartridge $FF7D is the reset line. */
static uint8_t fm_detect(void)
{
  uint8_t ok;
  SSG_ADDR = 2;
  SSG_DATA = 0x5A;
  SSG_ADDR = 2;
  ok = SSG_DATA == 0x5A;
  SSG_ADDR = 2;
  SSG_DATA = 0xA4;
  SSG_ADDR = 2;
  ok = ok && SSG_DATA == 0xA4;
  SSG_ADDR = 2;
  SSG_DATA = 0;
  return ok;
}

static void opll_write(uint8_t reg, uint8_t value)
{
  uint8_t d;
  OPLL_REG = reg;
  OPLL_DATA = value;
  for (d = 0; d < 4; ++d) {             /* the chip needs 23.5 us */
  }
}

/* SuperSprite FM+: YM2413 silent, its YM2149 silent too. */
static void fm_init(void)
{
  uint8_t r;
  opll_write(0x0E, 0);
  for (r = 0x20; r <= 0x28; ++r) {
    opll_write(r, 0);
  }
  for (r = 8; r <= 10; ++r) {
    SSG_ADDR = r;
    SSG_DATA = 0;
  }
}

#endif /* SUPERSPRITE_VM */

#ifdef SOUND_PROBE_OPL
/* An OPL2/OPL3 (the Multi-Pak's YMF262): address/status at $FF50, data at
 * $FF51 (the AdLib's way, as I take the card to have it; untested on one).
 * The AdLib detection: both timers' flags clear after a reset, and timer 1
 * (started at its fastest) sets its flag, bits 7 and 6 of the status. In
 * the OPL3's OPL2 mode, which is how the chip starts. */
#define OPL_A (*(volatile uint8_t *)0xFF50)
#define OPL_D (*(volatile uint8_t *)0xFF51)

static void opl_put(uint8_t reg, uint8_t value)
{
  uint8_t d;
  OPL_A = reg;
  for (d = 0; d < 3; ++d) {
  }
  OPL_D = value;
  for (d = 0; d < 20; ++d) {            /* the chip needs 23 us */
  }
}

/* 0, or what $FF7F must hold while the chip is written: the MEGAmini has
 * its YMF262 in a "virtual slot" 5 (/SCS nibble 0100). The overlays' write
 * routines select it and put $FF7F back (opll_player.asm, ovl_sfx.asm). */
uint8_t opl_mpi;

static uint8_t opl_probe(void)
{
  uint8_t s1, s2, d, r;
  opl_put(4, 0x60);
  opl_put(4, 0x80);
  s1 = OPL_A;
  opl_put(2, 0xFF);
  opl_put(4, 0x21);
  for (d = 0; d < 250; ++d) {           /* 80 us */
  }
  for (d = 0; d < 250; ++d) {
  }
  s2 = OPL_A;
  opl_put(4, 0x60);
  opl_put(4, 0x80);
  if ((s1 & 0xE0) != 0 || (s2 & 0xE0) != 0xC0) {
    return 0;
  }
  for (r = 0xB0; r <= 0xB8; ++r) {      /* every voice off */
    opl_put(r, 0);
  }
  return 1;
}

/* As it stands (a card in a slot), then as a MEGAmini's, whose audio is also
 * sent back to the cartridge port ($FF42 in virtual slot 16). Not tried on
 * one. Skipped with the floppy in slot 1: an MPI without virtual slots would
 * read 0100 as slot 1. */
static uint8_t opl_detect(void)
{
  uint8_t saved, found;
  opl_mpi = 0;
  if (opl_probe()) {
    return 1;
  }
  saved = *(volatile uint8_t *)0xFF7F;
  if (!(saved & 3)) {
    return 0;
  }
  opl_mpi = (uint8_t)((saved & 0xF0) | 0x04);
  *(volatile uint8_t *)0xFF7F = opl_mpi;
  found = opl_probe();
  if (found) {
    *(volatile uint8_t *)0xFF7F = (uint8_t)((saved & 0xF0) | 0x0F);
    *(volatile uint8_t *)0xFF42 = 0x04;
  }
  else {
    opl_mpi = 0;
  }
  *(volatile uint8_t *)0xFF7F = saved;
  return found;
}
#endif

/* ---- which GIME: 1 on a PAL machine, + 2 for a 1987 one ---- */
/* 1 if a frame is longer than 289 scan lines: 262 or 263 on NTSC, 312 on PAL.
 * The GIME's timer, counting lines, is started at one vertical sync (PIA0's CB1
 * flag, cleared by reading its data port) and has run out by the next, or not.
 * (Not a count of horizontal syncs: a PAL machine may leave 50 of them out.)
 * With interrupts masked; 0 if no vertical sync comes. In assembly: CMOC drops
 * a register's read if its value isn't used and another read follows. */
static asm uint8_t long_frame(void)
{
  asm {
        pshs    cc
        orcc    #$50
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
        lda     #$08                    ; (the vsync's alone, as platform.c has it)
        sta     $FF92
        puls    cc
  }
}

/* The lines the GIME's timer adds to its count: 2, or 1 in the 1987 GIME. A
 * count of 1 runs out 87 or 131 times in a frame (104 or 156 on PAL). */
static asm uint8_t timer_lag(void)
{
  asm {
        pshs    cc
        orcc    #$50
        lda     #$20
        sta     $FF92
        ldx     #0
        clrb
        lda     $FF02
tl_1    lda     $FF03
        bmi     tl_vs
        leax    1,x
        bne     tl_1
tl_vs   lda     $FF02
        lda     #1
        sta     $FF95
        clr     $FF94
tl_2    lda     $FF92
        bita    #$20
        beq     tl_3
        incb
tl_3    leax    1,x
        beq     tl_end
        lda     $FF03
        bpl     tl_2
tl_end  clr     $FF94
        clr     $FF95
        lda     #$08                    ; (the vsync's alone, as platform.c has it)
        sta     $FF92
        cmpb    #117
        ldb     #2
        bcs     tl_out  puls    cc
        decb
tl_out  puls    cc
  }
}

static uint8_t gime_probe(void)
{
  uint8_t kind = long_frame();
  if (timer_lag() == 1) kind |= 2;
  return kind;
}

/* Find the Speech/Sound Cartridge, in a Multi-Pak too. There its sound comes
 * out only while bits 4-5 of $FF7F pick its slot, so they are left that way;
 * bits 0-1 (the floppy controller's) are put back. SSC_SLOT forces a slot. */
static uint8_t ssc_find(void)
{
  uint8_t saved = *(volatile uint8_t *)0xFF7F;
  uint8_t i, slot, mpi;
  *(volatile uint8_t *)0xFF7F = (uint8_t)(saved ^ 0x30);
  mpi = ((*(volatile uint8_t *)0xFF7F ^ saved) & 0x33) == 0x30;
  *(volatile uint8_t *)0xFF7F = saved;
  ssc_sel = saved;
  if (!mpi) {
    return ssc_init();
  }
  for (i = 0; i < 4; ++i) {
    slot = i < 2 ? (uint8_t)(1 - i) : i;     /* slots 2, 1, 3, 4 */
    if (SSC_SLOT ? slot != (uint8_t)(SSC_SLOT - 1) : slot == (saved & 3)) {
      continue;
    }
    ssc_sel = (uint8_t)((saved & 0xCC) | (slot << 4) | slot);
    *(volatile uint8_t *)0xFF7F = ssc_sel;
    if (ssc_init()) {
      *(volatile uint8_t *)0xFF7F = (uint8_t)((saved & 0xCF) | (slot << 4));
      return 1;
    }
  }
  *(volatile uint8_t *)0xFF7F = saved;
  ssc_sel = saved;
  return 0;
}
