; SPUTM-CoCo - v3 native mode: the room image decoder's step (6809)
;
; C interface (v3_native_strip.h):
;   uint8_t v3_native_image_step(v3_image_job *job, uint16_t budget);
; Exactly the C step it replaced (0 error, 1 more, 2 done), but a column run
; at a time: the colour, the pair phase and the pixel's side are fixed down a
; column, so the inner loops are 4 to 9 cycles of work a pixel (the C: well
; over a thousand). job fields: src 0, out 2, len 4, pos 6, remaining 8,
; height 10, x 11, y 12, count 13, pair 14, phase 15, mode 16, color 17.
; CMOC calling convention: arguments on the stack; U and Y are kept.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

        SECTION code

_v3_native_image_step   EXPORT

; locals: 0,1 budget; 2,3 n (16 bits); 4,5 values (pair); 6 side of x
_v3_native_image_step
        PSHS    U,Y
        LEAS    -8,S
        LDU     14,S                    ; job
        LDD     16,S                    ; budget, held to what remains
        CMPD    8,U
        BLS     ni_b
        LDD     8,U
ni_b    STD     ,S
        LBEQ    ni_end
ni_run  LDA     13,U                    ; count
        BNE     ni_have
        LBSR    ni_get                  ; a new op
        LBCS    ni_fail
        STA     2,S
        ANDA    #$0F
        STA     17,U                    ; color
        CLR     15,U                    ; phase
        LDA     2,S
        BMI     ni_hi
        CLR     16,U
        LSRA
        LSRA
        LSRA
        LSRA
        BRA     ni_cnt
ni_hi   LDB     #1
        BITA    #$40
        BEQ     ni_m1
        INCB
ni_m1   STB     16,U
        ANDA    #$3F
ni_cnt  STA     13,U
        LDA     16,U
        CMPA    #2
        BNE     ni_np
        LBSR    ni_get                  ; the pair byte
        LBCS    ni_fail
        STA     14,U
ni_np   TST     13,U
        BNE     ni_have
        LBSR    ni_get                  ; a long count
        LBCS    ni_fail
        STA     13,U
        LBEQ    ni_fail
ni_have LDA     10,U                    ; n = min(count, height-y, budget)
        SUBA    12,U
        CMPA    13,U
        BLS     ni_n1
        LDA     13,U
ni_n1   TST     ,S
        BNE     ni_n2
        CMPA    1,S
        BLS     ni_n2
        LDA     1,S
ni_n2   STA     3,S
        CLR     2,S
        LDB     12,U                    ; Y = out + y*4 + x/2
        LDA     #4
        MUL
        ADDD    2,U
        TFR     D,Y
        LDB     11,U
        LSRB
        LEAY    B,Y
        LDA     11,U
        ANDA    #1
        STA     6,S                     ; side
        LDB     3,S                     ; n
        LDA     16,U                    ; mode
        BEQ     ni_m0
        DECA
        LBEQ    ni_cp
        ; mode 2: two values alternate, from the phase
        LDA     14,U
        ANDA    #$F0
        STA     4,S                     ; even x: pair>>4 in the high nibble
        LDA     14,U
        ASLA
        ASLA
        ASLA
        ASLA
        TST     6,S
        BEQ     ni_p1
        LDA     14,U                    ; odd x: the low nibbles
        LSRA
        LSRA
        LSRA
        LSRA
        STA     4,S
        LDA     14,U
        ANDA    #$0F
ni_p1   STA     5,S
        LDA     15,U
        ANDA    #1
        BEQ     ni_p2
        LDA     4,S                     ; odd phase: the other first
        LDB     5,S
        STB     4,S
        STA     5,S
ni_p2   LDB     3,S
        STB     7,S                     ; (counter)
        TST     6,S
        BNE     ni_p3
ni_pe   LDA     4,S
        STA     ,Y
        DEC     7,S
        BEQ     ni_done
        LDA     5,S
        STA     4,Y
        LEAY    8,Y
        DEC     7,S
        BNE     ni_pe
        BRA     ni_done
ni_p3   LDA     ,Y
        ANDA    #$F0
        ORA     4,S
        STA     ,Y
        DEC     7,S
        BEQ     ni_done
        LDA     4,Y
        ANDA    #$F0
        ORA     5,S
        STA     4,Y
        LEAY    8,Y
        DEC     7,S
        BNE     ni_p3
        BRA     ni_done
        ; mode 0: the colour
ni_m0   LDA     17,U
        TST     6,S
        BNE     ni_mo
        ASLA
        ASLA
        ASLA
        ASLA
ni_me   STA     ,Y
        LEAY    4,Y
        DECB
        BNE     ni_me
        BRA     ni_done
ni_mo   STA     4,S
ni_mo1  LDA     ,Y
        ANDA    #$F0
        ORA     4,S
        STA     ,Y
        LEAY    4,Y
        DECB
        BNE     ni_mo1
        BRA     ni_done
        ; mode 1: the pixel to the left (0 at x = 0)
ni_cp   TST     6,S
        BNE     ni_co
        CLRA
        TST     11,U
        BEQ     ni_me                   ; x = 0: zeros
ni_ce   LDA     -1,Y
        ANDA    #$0F
        ASLA
        ASLA
        ASLA
        ASLA
        STA     ,Y
        LEAY    4,Y
        DECB
        BNE     ni_ce
        BRA     ni_done
ni_co   LDA     ,Y
        ANDA    #$F0
        STA     4,S
        LSRA
        LSRA
        LSRA
        LSRA
        ORA     4,S
        STA     ,Y
        LEAY    4,Y
        DECB
        BNE     ni_co
ni_done LDA     13,U                    ; the run is over
        SUBA    3,S
        STA     13,U
        LDA     15,U
        ADDA    3,S
        STA     15,U
        LDA     12,U
        ADDA    3,S
        CMPA    10,U
        BNE     ni_y
        CLRA
        INC     11,U
ni_y    STA     12,U
        LDD     8,U
        SUBD    2,S
        STD     8,U
        LDD     ,S
        SUBD    2,S
        STD     ,S
        LBNE    ni_run
ni_end  LDD     8,U
        LDB     #1
        TSTA
        BNE     ni_out
        TST     9,U
        BNE     ni_out
        INCB
        BRA     ni_out
ni_fail CLRB
ni_out  LEAS    8,S
        PULS    U,Y,PC

; the next source byte in A (carry set at the end of the data)
ni_get  LDD     6,U
        CMPD    4,U
        BHS     ni_eof
        LDX     0,U
        LEAX    D,X
        LDA     ,X
        INC     7,U
        BNE     ni_gk
        INC     6,U
ni_gk   ANDCC   #$FE
        RTS
ni_eof  ORCC    #1
        RTS

        ENDSECTION
