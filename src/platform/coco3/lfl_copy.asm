; SPUTM-CoCo - copying out of a sector (v3_lfl_disk.c)
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

        SECTION code

_lfl_copy       EXPORT

; void lfl_copy(void *dst, const void *src, uint16_t n, uint8_t key): n (1 to
; 256) bytes, each exclusive-ored with key: the game files are scrambled
_lfl_copy
        PSHS    U,Y
        LDX     6,S                     ; dst
        LDU     8,S                     ; src
        LDD     10,S                    ; n
        LSRA
        RORB                            ; pairs; carry: one more byte
        PSHS    CC
        PSHS    B                       ; S: pairs CC Y U ret dst src n key
        TSTB
        BEQ     lc_rem
        LDA     15,S
        STA     lc_a+1
        STA     lc_b+1
lc_lp   PULU    D
lc_a    EORA    #0                      ; (the key)
lc_b    EORB    #0
        STD     ,X++
        DEC     ,S
        BNE     lc_lp
lc_rem  LEAS    1,S
        PULS    CC
        BCC     lc_out
        LDA     ,U
        EORA    13,S
        STA     ,X
lc_out  PULS    Y,U,PC

        ENDSECTION
