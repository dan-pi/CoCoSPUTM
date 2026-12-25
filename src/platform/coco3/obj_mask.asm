; SPUTM-CoCo - v3: an object's mask strip onto the view mask (6809)
;
; C interface (v3_object_mask.h):
;   uint8_t v3_object_mask_apply(int16_t strip, int16_t y, uint8_t height,
;                                const uint8_t *mask, uint8_t combine_or);
; The rows are clipped once to 0-199, then copied (or ORed) down the strip's
; 200-byte column of block $2C in slot 4: about 14 cycles a row (the C was
; about 500). CMOC calling convention: arguments on the stack, bytes widened to
; 16 bits; U and Y are kept. Slot 4 is restored. (Split from obj_asm.asm so the
; two fit their banks.)
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

VIEW_MASK       EQU     $2C             ; V3_FH_VIEW_MASK
MMU_SLOT4       EQU     $FFA4

        SECTION code

_v3_object_mask_apply   EXPORT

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
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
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
