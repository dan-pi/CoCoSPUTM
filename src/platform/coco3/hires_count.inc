; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; the end of hires_sample (input_asm.asm): there, or in sound_firq.asm
        LDA     #$FC                    ; the count's high byte: 4 x 256 at most
        PSHS    A
        LDA     #$02
        STA     DAC-HS_X,X           ; off it goes
hs_cnt  LDA     PIA0_DA-HS_X,X
        BMI     hs_got
        INCB
        BNE     hs_cnt
        INC     ,S
        BNE     hs_cnt                  ; (to 0: nothing there)
hs_got  LDA     #$FE
        STA     DAC-HS_X,X
        PULS    A
        STD     _hires_count
        CLR     _hires_want
        PULS    A
        STA     PIA1_CB-HS_X,X
        PULS    A,B
        STA     PIA0_CA-HS_X,X
        STB     PIA0_CB-HS_X,X
        RTS
