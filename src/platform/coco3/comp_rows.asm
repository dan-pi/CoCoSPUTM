; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; v3: block copies and mask clears for the composite code (6809)
;
; C interface (v3_renderer_restore.c):
;   void comp_cols(uint16_t src, uint16_t dst, uint8_t n, uint8_t cols, uint16_t step);
; src is an offset in the data window at $8000 (slot 4, the composite), dst an
; offset in the one at $A000 (slot 5, the screen); both under $2000. For each
; of cols columns copies n rows (1-32): 4 bytes from src, on to the next 4, to
; dst, on to the next 256-byte row; the next column is step bytes further in
; src and 4 in dst. About 30 cycles a row.
; CMOC calling convention: arguments on the stack, bytes widened to 16 bits;
; U and Y are kept.


        SECTION code

        IMPORT  _cpu_is_6309            ; platform.c: 1 on a 6309 (native mode)

_comp_cols      EXPORT
_fastcopy_inv   EXPORT
_comp_cols
        PSHS    U,Y
        LDA     6,S                     ; src
        ORA     #$80
        STA     6,S
        LDA     8,S                     ; dst
        ORA     #$A0
        STA     8,S
        LEAS    -1,S                    ; the pairs of rows left
cr_col  LDU     7,S
        LDX     9,S
        LDB     12,S                    ; n: two rows a loop; carry: one over
        LSRB
        STB     ,S
        BCC     cr_two
        PULU    D,Y                     ; the 4 bytes in one go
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
cr_end  LDD     7,S
        ADDD    15,S                    ; step
        STD     7,S
        LDD     9,S
        ADDD    #4
        STD     9,S
        DEC     14,S                    ; cols
        BNE     cr_col
        LEAS    1,S
        PULS    Y,U,PC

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
