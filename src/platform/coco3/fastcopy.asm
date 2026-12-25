; SPUTM-CoCo - fastcopy (6809). In always-mapped memory (--low): code in
; several banks copies with it.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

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
