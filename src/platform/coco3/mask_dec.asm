; SPUTM-CoCo - v3 native mode: an object mask's run-length decoder (6809)
;
; C interface (v3_native_strip.h):
;   uint16_t v3_native_mask(const uint8_t *src, uint16_t len, uint8_t height,
;                           uint8_t *out);
; Exactly the C function it replaced: `height` bytes into out from runs of
; (count, then count bytes) or (count + $80, one byte repeated count times);
; the bytes used, 0 if the data is short or has a zero count.
; CMOC calling convention: arguments on the stack; U and Y are kept.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

        SECTION code

_v3_native_mask EXPORT

; after the pushes: 0,1 the end of src; 2 Y; 4 U; 6 return; 8 src; 10 len;
; 12 height (16 bits); 14 out.   X reads src, U writes out, Y counts rows left
_v3_native_mask
        PSHS    U,Y
        LEAS    -2,S
        LDY     12,S                    ; rows left (the byte, widened)
        BEQ     mk_fail
        LDX     8,S
        LDD     10,S
        ADDD    8,S
        STD     ,S                      ; the end of src
        LDU     14,S
mk_run  CMPX    ,S
        BHS     mk_fail
        LDB     ,X+                     ; the run's byte
        BMI     mk_rle
        BEQ     mk_fail
mk_lit  CMPX    ,S                      ; count literal bytes
        BHS     mk_fail
        LDA     ,X+
        STA     ,U+
        LEAY    -1,Y
        BEQ     mk_done
        DECB
        BNE     mk_lit
        BRA     mk_run
mk_rle  ANDB    #$7F
        BEQ     mk_fail
        CMPX    ,S
        BHS     mk_fail
        LDA     ,X+
mk_rep  STA     ,U+
        LEAY    -1,Y
        BEQ     mk_done
        DECB
        BNE     mk_rep
        BRA     mk_run
mk_done TFR     X,D                     ; the bytes used
        SUBD    8,S
        LEAS    2,S
        PULS    Y,U,PC
mk_fail CLRA
        CLRB
        LEAS    2,S
        PULS    Y,U,PC

        ENDSECTION
