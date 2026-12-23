; SPUTM-CoCo - fastzero and mask_clear (6809), apart from comp_rows.asm so
; that they can share their callers' code bank.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

        SECTION code

        IMPORT  _cpu_is_6309

_fastzero       EXPORT
_mask_clear     EXPORT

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
