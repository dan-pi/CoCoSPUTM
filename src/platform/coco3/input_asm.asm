; SPUTM-CoCo - read one axis of the right joystick port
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
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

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

        ENDSECTION

        SECTION bss
step    RMB     1
_sound_mux      RMB     1               ; 0 DAC, 1 cartridge (set by sound_asm)
        ENDSECTION
