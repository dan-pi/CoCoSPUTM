; SPUTM-CoCo - DRV_SFX.BIN's entry and chip write (sfx_ovl.c)
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

        INCLUDE "syms.inc"              ; (fm_write_AT, from the engine's map)
        IFNDEF  OPL_BASE
OPL_BASE        EQU     $FF50
        ENDC

        SECTION start
_sfx_entry      IMPORT
_sfx_reg        EXPORT
_sfx_opll       IMPORT

ovl_start
        LBRA    _sfx_entry              ; +0: the one entry

        SECTION code

; sfx_reg(reg, value), CMOC's call
_sfx_reg
        LDA     3,S
        LDB     5,S
        TST     _sfx_opll
        BEQ     sr_opl
        JSR     fm_write_AT             ; the YM2413
        RTS
sr_opl  PSHS    A                       ; the register
        LDA     $FF7F
        PSHS    A                       ; the slot select
        LDA     _opl_mpi_AT
        BEQ     sr_reg
        STA     $FF7F                   ; (a MEGAmini: its virtual slot)
sr_reg  LDA     1,S
        STA     OPL_BASE
        NOP
        NOP
        NOP
        NOP
        NOP
        NOP
        STB     OPL_BASE+1
        LDA     #20
sr_w    DECA
        BNE     sr_w
        TST     _opl_mpi_AT
        BEQ     sr_out
        LDA     ,S
        STA     $FF7F
sr_out  PULS    A
        PULS    A,PC
        ENDSECTION
