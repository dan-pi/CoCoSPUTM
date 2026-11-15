; SPUTM-CoCo - the C64 sound driver on an xSID: the C side of it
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
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

MPAK_SEL        EQU     $FF7F
MMU_SLOT4       EQU     $FFA4
BLOB            EQU     $8000
NSOUNDS         EQU     128

        SECTION code

_psid_blob_block EXPORT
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

_psid_blob_block FCB    0               ; first block of the blob, 0 = none
saved_cc        FCB     0
saved_sel       FCB     0
saved_mmu       RMB     3

; enter / leave: the SID's slot picked, the blob mapped (A, B, X used)
enter   TFR     CC,A
        ORCC    #$10                    ; (IRQ: it maps the blob too)
        STA     saved_cc
        LDA     MPAK_SEL
        STA     saved_sel
        ANDA    #$FC
        ORA     #XSID_SLOT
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

; uint8_t psid_driver(void): a driver was built in (C64 disks given to
; the build, for a game whose driver is translated)
_psid_driver
        LDB     sd_present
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
