; SPUTM-CoCo - v3: block copies and mask clears for the composite code (6809)
;
; C interface (v3_strip_composite.c):
;   void comp_rows(uint16_t src, uint16_t dst, uint8_t n);
; src is an offset in the data window at $8000 (slot 4, the composite), dst an
; offset in the one at $A000 (slot 5, the screen); both under $2000. Copies n
; rows (1-32): 4 bytes from src, on to the next 4, to dst, on to the next
; 256-byte row. About 38 cycles a row (the C loop was several hundred).
; CMOC calling convention: arguments on the stack, bytes widened to 16 bits;
; U and Y are kept.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

        SECTION code

        IMPORT  _cpu_is_6309            ; platform.c: 1 on a 6309 (native mode)

_comp_rows      EXPORT
_fastcopy_inv   EXPORT
_comp_rows
        PSHS    U,Y
        LDD     6,S                     ; src
        ORA     #$80
        TFR     D,U
        LDD     8,S                     ; dst
        ORA     #$A0
        TFR     D,X
        LDA     11,S                    ; n
        BEQ     cr_out
        PSHS    A                       ; (the count: PULU takes D)
        LSR     ,S                      ; two rows a loop; carry: one over
        BCC     cr_two
        PULU    D,Y
        STD     ,X
        STY     2,X
        LEAX    256,X
cr_two  TST     ,S
        BEQ     cr_end
cr_lp   PULU    D,Y
        STD     ,X
        STY     2,X
        LEAX    256,X
        PULU    D,Y
        STD     ,X
        STY     2,X
        LEAX    256,X
        DEC     ,S
        BNE     cr_lp
cr_end  LEAS    1,S
cr_out  PULS    Y,U,PC

; void fastcopy_inv(void *dst, const void *src, uint16_t n): n (at most 511)
; bytes, complemented on the way (the LFL disk sectors are stored inverted)
_fastcopy_inv
        PSHS    U,Y
        LDX     6,S                     ; dst
        LDU     8,S                     ; src
        LDD     10,S                    ; n
        LSRA
        RORB                            ; pairs; carry: one more byte
        PSHS    CC
        TSTB
        PSHS    B                       ; (the count: PULU takes D)
        BEQ     fi_rem
fi_lp   PULU    D
        COMA
        COMB
        STD     ,X++
        DEC     ,S
        BNE     fi_lp
fi_rem  LEAS    1,S
        PULS    CC
        BCC     fi_out
        LDA     ,U
        COMA
        STA     ,X
fi_out  PULS    Y,U,PC

        ENDSECTION
