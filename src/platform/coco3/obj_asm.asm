; SPUTM-CoCo - v3: object strips onto the composite and the view mask (6809)
;
; C interface (v3_strip_composite.h, v3_object_mask.h), as the C they replace:
;   uint8_t v3_composite_object_strip(uint8_t slot, int16_t y, uint8_t height,
;                                     const uint8_t *image, uint8_t transparent);
;   uint8_t v3_object_mask_apply(int16_t strip, int16_t y, uint8_t height,
;                                const uint8_t *mask, uint8_t combine_or);
; The rows are clipped once to 0-199, then each run (upper composite block,
; lower one) is one straight copy: 4 bytes a row, about 17 cycles (the C was
; about 800); the mask is about 14 a row (the C about 500). A transparent colour
; (0-15, 255 for none) takes about 140 a byte. CMOC calling convention: the
; arguments on the stack, bytes widened to 16 bits; U and Y are kept.
; Slot 5 ($A000) is the composite's, slot 4 ($8000) the mask's, both restored.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

COMP_FIRST      EQU     $0E             ; V3_FH_COMPOSITE_FIRST
VIEW_MASK       EQU     $2C             ; V3_FH_VIEW_MASK
MMU_SLOT4       EQU     $FFA4
MMU_SLOT5       EQU     $FFA5

        SECTION code

_v3_composite_object_strip      EXPORT
_v3_object_mask_apply           EXPORT

; locals: 0 saved slot 5; 1 rows; 2,3 temp; 4,5 first / lb; 6,7 sy0; 8,9 sy1;
; 10,11 the source. Arguments then: slot 19, y 20, height 23, image 24,
; transparent 27.
_v3_composite_object_strip
        PSHS    U,Y
        LEAS    -12,S
        LDA     MMU_SLOT5
        STA     ,S
        LDA     19,S
        CMPA    #48
        LBHS    co_fail
        LDD     24,S
        LBEQ    co_fail
        LDA     27,S
        STA     co_mode+1
        CMPA    #255
        BEQ     co_t1
        CMPA    #15
        LBHI    co_fail
        STA     co_tl+1
        ASLA
        ASLA
        ASLA
        ASLA
        STA     co_th+1
co_t1   LDA     23,S
        LBEQ    co_done
        LDD     20,S                    ; y
        BPL     co_yp
        COMA
        COMB
        ADDD    #1                      ; the rows above the screen
        TSTA
        LBNE    co_done
        CMPB    23,S
        LBHS    co_done
        STD     4,S
        LDD     #0
        STD     6,S
        BRA     co_ys
co_yp   CMPD    #200
        LBHS    co_done
        STD     6,S
        LDD     #0
        STD     4,S
co_ys   LDD     20,S
        ADDB    23,S
        ADCA    #0                      ; y + height
        CMPD    #200
        BLS     co_s1
        LDD     #200
co_s1   STD     8,S
        LDD     4,S                     ; the image from the first row on
        ASLB
        ROLA
        ASLB
        ROLA
        ADDD    24,S
        STD     10,S
        LDD     6,S                     ; the rows on the upper block (0-127)
        CMPD    #128
        BHS     co_p2
        LDD     8,S
        CMPD    #128
        BLS     co_m1
        LDD     #128
co_m1   SUBD    6,S
        STB     1,S
        LDA     19,S
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    #COMP_FIRST
        STA     MMU_SLOT5
        LDD     6,S
        ASLB
        ROLA
        ASLB
        ROLA
        STD     2,S
        LDA     19,S
        ANDA    #$0F
        ASLA
        CLRB
        ADDD    2,S
        ADDA    #$A0
        TFR     D,X
        LDU     10,S
        LDB     1,S
        BSR     co_run
        STU     10,S
co_p2   LDD     6,S                     ; the rows on the lower one (128-199)
        CMPD    #128
        BHS     co_q
        LDD     #128
co_q    STD     2,S
        LDD     8,S
        SUBD    2,S
        BLS     co_done
        STB     1,S
        LDA     19,S
        LDB     #COMP_FIRST+3
        CMPA    #28
        BLO     co_b
        INCB
        SUBA    #28
co_b    STB     MMU_SLOT5
        LDB     #32
        PSHS    A
        MUL
        ADDA    ,S+                     ; v * 288
        STD     4,S
        LDD     2,S
        SUBD    #128
        ASLB
        ROLA
        ASLB
        ROLA
        ADDD    4,S
        ADDA    #$A0
        TFR     D,X
        LDU     10,S
        LDB     1,S
        BSR     co_run
co_done LDA     ,S
        STA     MMU_SLOT5
        LDB     #1
        BRA     co_ret
co_fail LDA     ,S
        STA     MMU_SLOT5
        CLRB
co_ret  LEAS    12,S
        PULS    U,Y,PC

; B rows from U (4 bytes each) to X (on the composite), the transparent colour
; patched in at co_mode, co_th (high nibble) and co_tl (low)
co_run  PSHS    B
co_mode LDA     #0
        CMPA    #255
        BNE     co_tr
co_op   PULU    D,Y
        STD     ,X++
        STY     ,X++
        DEC     ,S
        BNE     co_op
        LEAS    1,S
        RTS
co_tr   LDB     ,S+
        CLRA
        ASLB
        ROLA
        ASLB
        ROLA
        TFR     D,Y                     ; bytes
tr_lp   LDA     ,U+
        LDB     ,X
        PSHS    A,B                     ; ,S the new byte, 1,S the old one
        ANDA    #$F0
co_th   CMPA    #0
        BNE     tr_1
        LDA     ,S
        ANDA    #$0F
        ANDB    #$F0
        PSHS    B
        ORA     ,S+
        STA     ,S
        LDB     1,S
tr_1    LDA     ,S
        ANDA    #$0F
co_tl   CMPA    #0
        BNE     tr_2
        LDA     ,S
        ANDA    #$F0
        ANDB    #$0F
        PSHS    B
        ORA     ,S+
        STA     ,S
tr_2    LDA     ,S
        LEAS    2,S
        STA     ,X+
        LEAY    -1,Y
        BNE     tr_lp
        RTS

; the mask: args strip 6, y 8, height 11, mask 12, combine_or 15
_v3_object_mask_apply
        PSHS    U,Y
        LDA     11,S
        BEQ     om_one
        LDD     6,S
        CMPD    #40
        BHS     om_one
        LDD     8,S
        BPL     om_pos
        COMA
        COMB
        ADDD    #1
        TSTA
        BNE     om_one
        CMPB    11,S
        BHS     om_one
        ADDD    12,S
        TFR     D,U
        LDY     #0
        BRA     om_ck
om_pos  CMPD    #200
        BHS     om_one
        TFR     D,Y
        LDU     12,S
om_ck   LDD     8,S
        ADDB    11,S
        ADCA    #0
        CMPD    #200
        BLS     om_n
        LDD     #200
om_n    PSHS    Y
        SUBD    ,S++
        PSHS    B                       ; the rows (args now 1 on)
        LDA     8,S
        LDB     #200
        MUL
        LEAX    D,Y
        LEAX    $8000,X
        LDA     MMU_SLOT4
        PSHS    A                       ; (args 2 on)
        LDA     #VIEW_MASK
        STA     MMU_SLOT4
        TST     17,S
        BNE     om_or
om_cp   LDA     ,U+
        STA     ,X+
        DEC     1,S
        BNE     om_cp
        BRA     om_end
om_or   LDA     ,U+
        ORA     ,X
        STA     ,X+
        DEC     1,S
        BNE     om_or
om_end  PULS    A
        STA     MMU_SLOT4
        LEAS    1,S
om_one  LDB     #1
        PULS    U,Y,PC

        ENDSECTION
