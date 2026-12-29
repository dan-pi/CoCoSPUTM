; CoCoSCUM - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; the C64 sound driver on an xSID: the C side of it
;
; The driver itself is the C64 version's own 6502 code translated to the
; 6809 at build time from the player's disks (tools/coco3/sid6502.py ->
; sid_drv.asm, bank 5 with this). These are its calls for sound_coco.c, as
; sid_player.h declares them. Around every call into the driver the SID's
; Multi-Pak slot is picked ($FF7F low bits = XSID_SLOT) and the C64 sounds'
; blob (psid_blob_block, three blocks) is mapped at $8000-$DFFF (slots
; 4-6), the C64 resource tables pointing into it; both are put back after,
; with IRQ masked meanwhile (the tick itself runs from the IRQ).
;
; The blob: 128 big-endian offsets (0 = no sound), then the sounds
; (tools/coco3/c64data.py blob). Resources 1-2 (the music code) and 3-5
; (its channel buffers) are the driver's own (sd_setup).
;
; CMOC calling convention: arguments on the stack, each byte argument
; widened to 16 bits (value in the low byte); U and Y preserved; a byte
; result in B.


MPAK_SEL        EQU     $FF7F
MMU_SLOT4       EQU     $FFA4
SID             EQU     $FF40
BLOB            EQU     $8000
NSOUNDS         EQU     128

        SECTION code

_psid_init      EXPORT
_psid_has       EXPORT
_psid_start     EXPORT
_psid_stop      EXPORT
_psid_stop_music EXPORT
_psid_stop_all  EXPORT
_psid_playing   EXPORT
_psid_music_playing EXPORT
_psid_tick      EXPORT
_psid_driver    EXPORT

_psid_blob_block IMPORT               ; sid_shared.asm
sd_init         IMPORT
sd_start        IMPORT
sd_stop         IMPORT
sd_stop_music   IMPORT
sd_stop_all     IMPORT
sd_tick         IMPORT
sd_playing      IMPORT
sd_music_on     IMPORT
sd_setup        IMPORT
sd_res_hi       IMPORT
sd_res_lo       IMPORT
sd_present      IMPORT

saved_cc        FCB     0
saved_sel       FCB     0
saved_mmu       RMB     3
sid_slot        FCB     XSID_SLOT
probe_n         FCB     0

; enter / leave: the SID's slot picked, the blob mapped (A, B, X used)
enter   TFR     CC,A
        ORCC    #$10                    ; (IRQ: it maps the blob too)
        STA     saved_cc
        LDA     MPAK_SEL
        STA     saved_sel
        ANDA    #$FC
        ORA     sid_slot
        STA     MPAK_SEL
        LDX     #MMU_SLOT4
        LDA     ,X                      ; (6 bits, as the other handlers keep them)
        ANDA    #$3F
        STA     saved_mmu
        LDA     1,X
        ANDA    #$3F
        STA     saved_mmu+1
        LDA     2,X
        ANDA    #$3F
        STA     saved_mmu+2
        LDA     _psid_blob_block
        STA     ,X+
        INCA
        STA     ,X+
        INCA
        STA     ,X
        RTS

leave   LDX     #MMU_SLOT4
        LDA     saved_mmu
        STA     ,X
        LDA     saved_mmu+1
        STA     1,X
        LDA     saved_mmu+2
        STA     2,X
        LDA     saved_sel
        STA     MPAK_SEL
        LDA     saved_cc
        TFR     A,CC
        RTS

; the driver's calls, A = argument; U and Y are the C code's (the
; translated driver uses A, B, X and the stack only). The calls are
; generated for the game (sid6502.py: its layout's api).
call    PSHS    A,X                     ; (X: the routine)
        LBSR    enter
        PULS    A,X
        JSR     ,X
        LBRA    leave

; void psid_init(void): the tables, the SID's waveform generators
; synchronised, the driver reset
_psid_init
        PSHS    Y,U
        LBSR    enter
        LDX     #sd_res_hi              ; resource tables from the blob
        LDY     #sd_res_lo
        LDU     #BLOB
        CLRB
pi_res  CLR     ,X
        CLR     ,Y
        TST     _psid_blob_block
        BEQ     pi_next
        TST     sd_present
        BEQ     pi_next
        PSHS    B
        LDD     ,U
        BEQ     pi_none
        ADDD    #BLOB
        STA     ,X
        STB     ,Y
pi_none PULS    B
pi_next LEAX    1,X
        LEAY    1,Y
        LEAU    2,U
        INCB
        CMPB    #NSOUNDS
        BLO     pi_res
        JSR     sd_setup                ; the driver's own ids (code, buffers)
        JSR     sd_init                 ; (the game's: SID silent, driver reset)
        LBSR    leave
        PULS    Y,U,PC

; uint8_t psid_driver(void): a driver was built in AND an xSID answers in
; one of the Multi-Pak's slots (stored in sid_slot)
_psid_driver
        LDB     sd_present
        LBEQ    pd_none
        PSHS    CC
        ORCC    #$50
        LDA     MPAK_SEL
        STA     saved_sel
        EORA    #$30                    ; a Multi-Pak? (the CTS bits)
        STA     MPAK_SEL
        LDB     MPAK_SEL
        LDA     saved_sel
        STA     MPAK_SEL
        EORB    saved_sel
        ANDB    #$33
        CMPB    #$30
        BNE     pd_fail
        CLR     sid_slot
pd_slot LDA     saved_sel
        ANDA    #3
        CMPA    sid_slot
        BEQ     pd_next                 ; (skip the floppy controller's slot)
        LDA     saved_sel
        ANDA    #$FC
        ORA     sid_slot
        STA     MPAK_SEL
        LDD     #$FFFF
        STD     SID+$0E
        LDA     #$80
        STA     SID+$12
        LDB     #64
pd_w    DECB
        BNE     pd_w
        CLR     probe_n
        LDB     #16
        LDA     SID+$1B
pd_r    LDX     #8
pd_dly  LEAX    -1,X
        BNE     pd_dly
        CMPA    SID+$1B
        BEQ     pd_same
        LDA     SID+$1B
        INC     probe_n
pd_same DECB
        BNE     pd_r
        CLR     SID+$12
        LDA     probe_n
        CMPA    #3
        BHI     pd_yes
pd_next INC     sid_slot
        LDA     sid_slot
        CMPA    #4
        BLO     pd_slot
pd_fail CLRB
        BRA     pd_out
pd_yes  LDB     #1
pd_out  LDA     saved_sel
        STA     MPAK_SEL
        PULS    CC
        RTS
pd_none CLRB
        RTS

; uint8_t psid_has(uint8_t id)
_psid_has
        LDB     3,S
        CMPB    #NSOUNDS
        BHS     ph_no
        LDX     #sd_res_hi
        LDB     B,X                     ; (B < 128: a positive offset)
        BEQ     ph_out
        LDB     #1
ph_out  RTS
ph_no   CLRB
        RTS

; void psid_start(uint8_t id): as the game's engine starts a sound (music
; or an effect: sd_start, generated for the game)
_psid_start
        LDB     3,S
        CMPB    #NSOUNDS
        BHS     ps_out
        LDX     #sd_res_hi
        TST     B,X
        BEQ     ps_out                  ; (no such sound)
        TFR     B,A
        LDX     #sd_start
        LBRA    call
ps_out  RTS

; void psid_stop(uint8_t id)
_psid_stop
        LDA     3,S
        LDX     #sd_stop
        LBRA    call

; void psid_stop_music(void)
_psid_stop_music
        LDX     #sd_stop_music
        LBRA    call

; void psid_stop_all(void)
_psid_stop_all
        LDX     #sd_stop_all
        LBRA    call

; void psid_tick(void): one 60 Hz tick (the IRQ's)
_psid_tick
        LDX     #sd_tick
        LBRA    call

; uint8_t psid_playing(uint8_t id): the sound playing (or about to)
_psid_playing
        LDA     3,S
        JMP     sd_playing              ; (reads the driver's state only)

; uint8_t psid_music_playing(void)
_psid_music_playing
        JMP     sd_music_on

        ENDSECTION
