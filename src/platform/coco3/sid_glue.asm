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

sd_tick         IMPORT
sd_reset_sid    IMPORT
sd_reset_player IMPORT
sd_init_sound   IMPORT
sd_stop_sound   IMPORT
sd_stop_music   IMPORT
sd_init_music   IMPORT
sd_setup        IMPORT
sd_res_hi       IMPORT
sd_res_lo       IMPORT
sd_queue        IMPORT
sd_chanmap      IMPORT
sd_music_on     IMPORT
sd_song         IMPORT
sd_fe71         IMPORT
sd_fea1         IMPORT
sd_fea2         IMPORT
sd_fea3         IMPORT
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
        LDA     ,X
        STA     saved_mmu
        LDA     1,X
        STA     saved_mmu+1
        LDA     2,X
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
; translated driver uses A, B, X and the stack only)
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
        JSR     sd_setup                ; ids 1-5: the driver's own
        LDA     #1
        STA     sd_fea3                 ; the music code's id
        LDA     sd_res_hi+1
        STA     sd_fea1
        LDA     sd_res_lo+1
        STA     sd_fea2
        LDX     #XSID_BASE
        LDA     #8
        STA     4,X
        STA     11,X
        STA     18,X
        CLR     4,X
        CLR     11,X
        CLR     18,X
        JSR     sd_reset_sid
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

; void psid_start(uint8_t id): music (header byte 4 = 7) through
; initMusic, an effect through stopSound + initSound (and the queue
; flag the engine's main loop sets)
_psid_start
        LDB     3,S
        CMPB    #NSOUNDS
        BHS     ps_out
        PSHS    B                       ; the id
        LBSR    enter
        LDB     ,S
        LDX     #sd_res_hi
        LDA     B,X
        BEQ     ps_none
        LDX     #sd_res_lo
        LDB     B,X
        TFR     D,X
        LDA     4,X
        CMPA    #7
        BNE     ps_fx
        LDA     #1                      ; music: the code resource's address
        STA     sd_fea3
        LDA     sd_res_hi+1
        STA     sd_fea1
        LDA     sd_res_lo+1
        STA     sd_fea2
        LDA     ,S
        JSR     sd_init_music
        BRA     ps_none
ps_fx   LDA     ,S
        JSR     sd_stop_sound
        LDA     ,S
        JSR     sd_init_sound
        LDA     #1
        STA     sd_fe71
ps_none LBSR    leave
        LEAS    1,S
ps_out  RTS

; void psid_stop(uint8_t id)
_psid_stop
        LDA     3,S
        LDX     #sd_stop_sound
        LBRA    call

; void psid_stop_music(void)
_psid_stop_music
        LDX     #sd_stop_music
        LBRA    call

; void psid_stop_all(void)
_psid_stop_all
        LDX     #sd_reset_player
        LBRA    call

; void psid_tick(void): one 60 Hz tick (the IRQ's)
_psid_tick
        LBSR    enter
        LDX     #sd_res_hi
        LDB     sd_fea3
        LDA     B,X
        STA     sd_fea1
        LDX     #sd_res_lo
        LDA     B,X
        STA     sd_fea2
        JSR     sd_tick
        LBRA    leave

; uint8_t psid_playing(uint8_t id): the music as that song, or the id in a
; channel's queue or playing on one of the first four
_psid_playing
        LDA     3,S
        CMPA    sd_song
        BNE     pp_ch
        TST     sd_music_on
        BNE     pp_yes
pp_ch   LDB     #3
pp_lp   LDX     #sd_queue
        CMPA    B,X
        BEQ     pp_yes
        LDX     #sd_chanmap
        CMPA    B,X
        BEQ     pp_yes
        DECB
        BPL     pp_lp
        CLRB
        RTS
pp_yes  LDB     #1
        RTS

; uint8_t psid_music_playing(void)
_psid_music_playing
        CLRB
        TST     sd_music_on
        BEQ     pm_out
        INCB
pm_out  RTS

        ENDSECTION
