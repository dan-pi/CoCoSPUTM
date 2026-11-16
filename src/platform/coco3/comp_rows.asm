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
_fastcopy       EXPORT
_fastzero       EXPORT
_fastcopy_inv   EXPORT
_mask_clear     EXPORT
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
cr_lp   PULU    D,Y
        STD     ,X
        STY     2,X
        LEAX    256,X
        DEC     ,S
        BNE     cr_lp
        LEAS    1,S
cr_out  PULS    Y,U,PC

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

; void fastzero(void *dst, uint16_t n)
_fastzero
        PSHS    U,Y
        LDX     6,S
        TST     _cpu_is_6309
        BEQ     fz_09
        LDD     8,S                     ; 6309: TFM from a zero byte
        BEQ     fz_out
        TFR     D,W
        CLR     ,-S
        TFM     S,X+
        LEAS    1,S
        BRA     fz_out
fz_09   LDD     8,S
        PSHS    B
        LSRA
        RORB
        LSRA
        RORB
        TFR     B,A
        PSHS    A
        BEQ     fz_rem
        LDD     #0
fz_lp   STD     ,X++
        STD     ,X++
        DEC     ,S
        BNE     fz_lp
fz_rem  LEAS    1,S
        PULS    A
        ANDA    #3
        BEQ     fz_out
fz_by   CLR     ,X+
        DECA
        BNE     fz_by
fz_out  PULS    Y,U,PC

; void mask_clear(const uint8_t *mask, uint8_t *canvas, uint16_t n, uint8_t bit):
; for n rows, the canvas byte goes to 0 where the mask byte has the bit
_mask_clear
        PSHS    U,Y
        LDU     6,S                     ; mask
        LDY     8,S                     ; canvas
        LDX     10,S                    ; n (LEAX sets Z, LEAU doesn't: X counts)
        LDA     13,S
        STA     mk_and+1                ; the bit patched into the loop
        LEAX    ,X
        BEQ     mk_out
mk_px   LDA     ,U+
mk_and  ANDA    #$00
        BEQ     mk_k
        CLR     ,Y
mk_k    LEAY    1,Y
        LEAX    -1,X
        BNE     mk_px
mk_out  PULS    Y,U,PC

        ENDSECTION
