; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; read one axis of the right joystick port
;
;   uint8_t input_read_axis(uint8_t vertical);   returns 0-63
;
; Same successive approximation as Color BASIC's JOYSTK routine ($A9E9 in
; the CoCo 3 ROM): DAC value $80, step $40, write value with bit 1 set,
; step up if $FF00 bit 7 is set, down otherwise, six steps.
;
; The DAC and the axis-select lines are shared with sound output, so while
; reading this routine masks FIRQ (no sample may land mid-read), mutes the
; sound output, and afterwards puts the sound source back (the DAC, or the
; cartridge while music plays: sound_mux), writes silence and restores the
; mute state.


PIA0_DA EQU     $FF00
PIA0_CA EQU     $FF01
PIA0_CB EQU     $FF03
DAC     EQU     $FF20
PIA1_CB EQU     $FF23

        SECTION code
_input_read_axis        EXPORT
_sound_mux              EXPORT

; Stack after PSHS CC and PSHS A: 0 saved PIA1_CB, 1 CC, 2-3 return,
; 4-5 argument (vertical in the low byte, 5).
_input_read_axis
        PSHS    CC
        ORCC    #$40                    ; mask FIRQ
        LDA     PIA1_CB
        PSHS    A
        ANDA    #$F7                    ; mute sound output
        STA     PIA1_CB
        LDA     PIA0_CA                 ; select horizontal or vertical
        ANDA    #$F7
        TST     5,S
        BEQ     sel_h
        ORA     #$08
sel_h   STA     PIA0_CA
        LDA     PIA0_CB                 ; right port
        ANDA    #$F7
        STA     PIA0_CB
        LDB     #$80
        LDA     #$40
        STA     step
axis_loop
        TFR     B,A
        ORA     #$02
        STA     DAC
        LDA     PIA0_DA
        BMI     axis_up
        SUBB    step
        BRA     axis_next
axis_up ADDB    step
axis_next
        LSR     step
        LDA     step
        CMPA    #$01
        BNE     axis_loop
        LSRB                            ; 8-bit value -> 0-63
        LSRB
        LDA     PIA0_CA                 ; sound source back: select 1 low,
        ANDA    #$F7
        STA     PIA0_CA
        LDA     PIA0_CB                 ; select 2 high for the cartridge
        ANDA    #$F7
        TST     _sound_mux
        BEQ     src_dac
        ORA     #$08
src_dac STA     PIA0_CB
        LDA     #$82                    ; silence until the next sample
        STA     DAC
        PULS    A
        STA     PIA1_CB                 ; mute state as it was
        PULS    CC,PC

        IFDEF   HIRES_MOUSE
; void hires_sample(void): one axis through Tandy's Hi-Res Joystick Interface
; (input_hires.c), from the FIRQ at the picture's top (sound_firq.asm), so
; with interrupts masked and only A, B and X to use. The cassette output is
; the DAC's: high empties the ramp's capacitor, low starts the ramp, and
; $FF00 bit 7 comes on as it passes the mouse's voltage. 13 cycles a count.
HS_X    EQU     $FF11
_hires_sample   EXPORT
_hires_want     IMPORT
        IFDEF   GAME_LOOM
_hires_count    IMPORT
        ELSE
hires_count_up  IMPORT
        ENDC
_hires_sample
        LDX     #HS_X                   ; (near $FF01, $FF03 and $FF20: short offsets)
        LDA     PIA0_CA-HS_X,X                  ; which axis, which port: as they were
        LDB     PIA0_CB-HS_X,X
        PSHS    A,B
        ANDB    #$F7                    ; the right port
        STB     PIA0_CB-HS_X,X
        LDB     PIA1_CB-HS_X,X
        PSHS    B
        ANDB    #$F7                    ; no sound out meanwhile
        STB     PIA1_CB-HS_X,X
        ANDA    #$F7
        LDB     _hires_want
        LSRB
        BCC     hs_ax
        ORA     #$08
hs_ax   STA     PIA0_CA-HS_X,X
        LDD     #$FE8C                  ; empty it (140 x 5 cycles)
        STA     DAC-HS_X,X
hs_dis  DECB
        BNE     hs_dis
        IFDEF   GAME_LOOM
        INCLUDE "hires_count.inc"
        ELSE
        LBRA    hires_count_up          ; (sound_firq.asm: there is no room for all of it here)
        ENDC
        ENDC
        ENDSECTION

        SECTION bss
step    RMB     1
_sound_mux      RMB     1               ; 0 DAC, 1 cartridge (set by sound_asm)
        ENDSECTION
