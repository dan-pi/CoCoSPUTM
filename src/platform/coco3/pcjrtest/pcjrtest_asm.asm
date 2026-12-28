; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; pcjr_player.asm's calls for the test program, and a q_pair
; that logs each AY write (register, value) instead of queueing it.
        SECTION code
_pjt_begin      EXPORT
_pjt_tick       EXPORT
_pjt_log        EXPORT
_pjt_n          EXPORT
q_pair          EXPORT
pcjr_begin      IMPORT
pcjr_tick       IMPORT

; void pjt_begin(uint8_t block, uint16_t offset)
_pjt_begin
        LDA     3,S
        LDX     4,S
        PSHS    CC
        ORCC    #$50
        LBSR    pcjr_begin
        PULS    CC,PC

; uint8_t pjt_tick(void): 0 when the music is over
_pjt_tick
        PSHS    CC
        ORCC    #$50
        LBSR    pcjr_tick
        BEQ     pt_over
        LDB     #1
        PULS    CC,PC
pt_over CLRB
        PULS    CC,PC

; q_pair: A = register, B = value, logged
q_pair  PSHS    D,X
        LDX     _pjt_n
        CMPX    #1024
        BHS     qp_out
        LEAX    1,X
        STX     _pjt_n
        LEAX    -1,X
        TFR     X,D
        LSLB
        ROLA
        ADDD    #_pjt_log
        TFR     D,X
        LDD     ,S
        STD     ,X
qp_out  PULS    D,X,PC
_pjt_n  FDB     0
_pjt_log RMB    2048
        ENDSECTION
