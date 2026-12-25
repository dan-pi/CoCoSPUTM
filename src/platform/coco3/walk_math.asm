; SPUTM-CoCo - v3 walkboxes: the multiplies, divide and edge test of
; walk_box_v3.inc (6809). CMOC's 32-bit routines took about half of Loom's
; time while an actor walked.
;
;   void wb_mul(int32_t *out, int16_t a, int16_t b);      *out = a*b
;   void wb_mul32(int32_t *n, int16_t m);                 *n = *n * m (low 32 bits)
;   void wb_div(int32_t *n, const int32_t *d);            *n = *n / *d (towards 0)
;   uint8_t wb_slope(const pt *a, const pt *b, const pt *p);
;       (b.y-a.y)*(p.x-a.x) <= (p.y-a.y)*(b.x-a.x), exact for any int16
; CMOC calling convention: arguments on the stack; U and Y are kept.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

        SECTION code

_wb_mul         EXPORT
_wb_mul32       EXPORT
_wb_div         EXPORT
_wb_slope       EXPORT

; X: 4 bytes of result, then a (4,X) and b (6,X), unsigned.
mulu    LDA     5,X
        LDB     7,X
        MUL
        STD     2,X
        LDA     4,X
        LDB     6,X
        MUL
        STD     ,X
        LDA     4,X
        LDB     7,X
        MUL
        ADDD    1,X
        STD     1,X
        BCC     mu1
        INC     ,X
mu1     LDA     5,X
        LDB     6,X
        MUL
        ADDD    1,X
        STD     1,X
        BCC     mu2
        INC     ,X
mu2     RTS

; negate the 32 bits at X
neg32   COM     ,X
        COM     1,X
        COM     2,X
        COM     3,X
        LDD     2,X
        ADDD    #1
        STD     2,X
        BCC     ng1
        LDD     ,X
        ADDD    #1
        STD     ,X
ng1     RTS

; work area: 0-3 result, 4-5 a, 6-7 b, 8 sign (bit 7)
_wb_mul PSHS    U,Y
        LEAS    -9,S            ; out 15,S  a 17,S  b 19,S
        LDA     17,S
        EORA    19,S
        STA     8,S
        LDD     17,S
        BPL     ml1
        COMA
        COMB
        ADDD    #1
ml1     STD     4,S
        LDD     19,S
        BPL     ml2
        COMA
        COMB
        ADDD    #1
ml2     STD     6,S
        LEAX    ,S
        BSR     mulu
        TST     8,S
        BPL     ml3
        BSR     neg32
ml3     LDY     15,S
        LDD     ,S
        STD     ,Y
        LDD     2,S
        STD     2,Y
        LEAS    9,S
        PULS    U,Y,PC

; work: 0-3 product, 4-5 a, 6-7 |m|, 8 sign, 9-12 |n|, 13-14 high part
_wb_mul32
        PSHS    U,Y
        LEAS    -15,S           ; n 21,S  m 23,S
        LDY     21,S
        LDD     ,Y
        STD     9,S
        LDD     2,Y
        STD     11,S
        LDA     ,Y
        EORA    23,S
        STA     8,S
        TST     9,S
        BPL     mw1
        LEAX    9,S
        LBSR    neg32
mw1     LDD     23,S
        BPL     mw2
        COMA
        COMB
        ADDD    #1
mw2     STD     6,S
        LDD     9,S             ; high half of n: only its low 16 bits count
        BEQ     mw3
        STD     4,S
        LEAX    ,S
        LBSR    mulu
        LDD     2,S
        BRA     mw4
mw3     LDD     #0
mw4     STD     13,S
        LDD     11,S
        STD     4,S
        LEAX    ,S
        LBSR    mulu
        LDD     ,S
        ADDD    13,S
        STD     ,S
        TST     8,S
        BPL     mw5
        LBSR    neg32
mw5     LDY     21,S
        LDD     ,S
        STD     ,Y
        LDD     2,S
        STD     2,Y
        LEAS    15,S
        PULS    U,Y,PC

; work: 0-3 dividend/quotient, 4-7 divisor, 8-11 remainder, 12 sign, 13 count
_wb_div PSHS    U,Y
        LEAS    -14,S           ; n 20,S  d 22,S
        LDY     20,S
        LDD     ,Y
        STD     ,S
        LDD     2,Y
        STD     2,S
        LDY     22,S
        LDD     ,Y
        STD     4,S
        LDD     2,Y
        STD     6,S
        LDA     ,S
        EORA    4,S
        STA     12,S
        TST     ,S
        BPL     dv1
        LEAX    ,S
        LBSR    neg32
dv1     TST     4,S
        BPL     dv2
        LEAX    4,S
        LBSR    neg32
dv2     LDD     4,S
        BNE     dvlong
; a 16-bit divisor: the remainder in D
        LDD     6,S
        BEQ     dvzero
        LDA     #32
dv3     LDB     ,S              ; skip the dividend's leading zero bytes
        BNE     dv4
        CMPA    #8
        BLS     dv4
        LDX     1,S
        STX     ,S
        LDB     3,S
        STB     2,S
        CLR     3,S
        SUBA    #8
        BRA     dv3
dv4     STA     13,S
        LDD     #0
dv5     ASL     3,S
        ROL     2,S
        ROL     1,S
        ROL     ,S
        ROLB
        ROLA
        BCS     dv6
        CMPD    6,S
        BLO     dv7
dv6     SUBD    6,S
        INC     3,S
dv7     DEC     13,S
        BNE     dv5
        BRA     dvsign
dvzero  LDD     #0
        STD     ,S
        STD     2,S
        BRA     dvsign
; a longer divisor: the quotient has at most 16 bits
dvlong  LDD     #0
        STD     8,S
        LDD     ,S
        STD     10,S
        LDD     2,S
        STD     ,S
        LDD     #0
        STD     2,S
        LDA     #16
        STA     13,S
dl1     ASL     1,S
        ROL     ,S
        ROL     11,S
        ROL     10,S
        ROL     9,S
        ROL     8,S
        LDD     8,S
        CMPD    4,S
        BLO     dl3
        BHI     dl2
        LDD     10,S
        CMPD    6,S
        BLO     dl3
dl2     LDD     10,S
        SUBD    6,S
        STD     10,S
        LDD     8,S
        SBCB    5,S
        SBCA    4,S
        STD     8,S
        INC     1,S             ; (the quotient bit)
dl3     DEC     13,S
        BNE     dl1
        LDD     ,S              ; the 16 quotient bits are in 0-1
        STD     2,S
        LDD     #0
        STD     ,S
dvsign  TST     12,S
        BPL     dv8
        LEAX    ,S
        LBSR    neg32
dv8     LDY     20,S
        LDD     ,S
        STD     ,Y
        LDD     2,S
        STD     2,Y
        LEAS    14,S
        PULS    U,Y,PC

; Y - X for signed words, exactly: the magnitude in D, the sign (bit 7)
; flipped into the byte at U.
diff    TFR     Y,D
        PSHS    X
        CMPD    ,S
        BGE     df1
        LDD     ,S
        STY     ,S
        SUBD    ,S++
        COM     ,U
        RTS
df1     SUBD    ,S++
        RTS

; work: 0-3 product, 4-5, 6-7 operands, 8 sign, 9-12 the first product
; args: a 19,S  b 21,S  p 23,S
_wb_slope
        PSHS    U,Y
        LEAS    -13,S
        ; first: (b.y - a.y) * (p.x - a.x)
        CLR     8,S
        LEAU    8,S
        LDX     21,S
        LDY     2,X
        LDX     19,S
        LDX     2,X
        BSR     diff
        STD     4,S
        LDX     23,S
        LDY     ,X
        LDX     19,S
        LDX     ,X
        BSR     diff
        STD     6,S
        BSR     product
        LDD     ,S
        STD     9,S
        LDD     2,S
        STD     11,S
        ; second: (p.y - a.y) * (b.x - a.x)
        CLR     8,S
        LDX     23,S
        LDY     2,X
        LDX     19,S
        LDX     2,X
        BSR     diff
        STD     4,S
        LDX     21,S
        LDY     ,X
        LDX     19,S
        LDX     ,X
        BSR     diff
        STD     6,S
        BSR     product
        LDD     9,S             ; first <= second ?
        CMPD    ,S
        BLT     sl_yes
        BGT     sl_no
        LDD     11,S
        CMPD    2,S
        BLS     sl_yes
sl_no   CLRB
        BRA     sl_out
sl_yes  LDB     #1
sl_out  LEAS    13,S
        PULS    U,Y,PC

; the signed product of 4-5 and 6-7 (magnitudes) with the sign at 8; the
; work area is 2 bytes further up here
product LEAX    2,S
        LBSR    mulu
        TST     10,S
        BPL     pr1
        LDD     2,S             ; (a zero product stays zero)
        BNE     pr0
        LDD     4,S
        BEQ     pr1
pr0     LBSR    neg32
pr1     RTS
        ENDSECTION
