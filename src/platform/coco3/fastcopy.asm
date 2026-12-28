; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; fastcopy (6809). In always-mapped memory (--low): code in
; several banks copies with it.


        SECTION code

        IMPORT  _cpu_is_6309            ; platform.c: 1 on a 6309 (native mode)

_fastcopy       EXPORT

; void fastcopy(void *dst, const void *src, uint16_t n): n bytes, the two not
; overlapping (4 at a time: about 9 cycles a byte, the C loop 116)
_fastcopy
        PSHS    U,Y
        LDX     6,S                     ; dst
        LDU     8,S                     ; src
        TST     _cpu_is_6309
        BEQ     fc_09
        LDD     10,S                    ; 6309: a TFM block move, 3 cycles a byte
        BEQ     fc_out
        TFR     D,W
        TFM     U+,X+
        BRA     fc_out
fc_09   LDD     10,S                    ; n
        PSHS    B                       ; n mod 4 follows the groups
        LSRA
        RORB
        LSRA
        RORB
        TFR     B,A                     ; groups (at most 255)
        PSHS    A
        BEQ     fc_rem
fc_lp   PULU    D,Y
        STD     ,X++
        STY     ,X++
        DEC     ,S
        BNE     fc_lp
fc_rem  LEAS    1,S
        PULS    A
        ANDA    #3
        BEQ     fc_out
fc_by   LDB     ,U+
        STB     ,X+
        DECA
        BNE     fc_by
fc_out  PULS    Y,U,PC

        ENDSECTION
