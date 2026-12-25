; SPUTM-CoCo - the script interpreter's byte and parameter reading, and the
; v2 games' opcode loop, in 6809 assembly (script.c keeps the variable forms).
; Bank of script.c (Makefile.coco3: E_COMPA1). CMOC calls: arguments as
; words from 2,S; byte results in B, words in D; U and Y kept.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

        SECTION code

_read_byte              EXPORT
_read_word              EXPORT
_resolve_next_param8    EXPORT
_resolve_next_param16   EXPORT

_pc             IMPORT
_opcode         IMPORT
_param_mask     IMPORT
_param_var8     IMPORT
_param_var16    IMPORT

; uint8_t resolve_next_param8(void): a variable if the opcode's next
; parameter bit is set, else the script's next byte
_resolve_next_param8
        LDB     _param_mask,PCR
        LSR     _param_mask,PCR
        ANDB    _opcode,PCR
        LBNE    _param_var8
_read_byte
        LDX     _pc,PCR
        LDB     ,X+
        STX     _pc,PCR
        RTS

; uint16_t resolve_next_param16(void): the same, a little-endian word
_resolve_next_param16
        LDB     _param_mask,PCR
        LSR     _param_mask,PCR
        ANDB    _opcode,PCR
        LBNE    _param_var16
_read_word
        LDX     _pc,PCR
        LDD     ,X++
        EXG     A,B
        STX     _pc,PCR
        RTS

        IFNDEF  SCUMM_V3
; void script_run_ops(uint8_t *valid, uint8_t *state): run_active_slot's
; loop: opcodes while the frame is valid, the slot running (frozen or not)
; and nothing has asked for a break. The handlers are C functions, which
; keep U and Y.
_script_run_ops         EXPORT
_break_script           IMPORT
_opcode_jump_table      IMPORT
_script_run_ops
        PSHS    Y,U
        LDU     6,S                     ; -> frame.valid
        LDY     8,S                     ; -> proc_state[slot]
ro_lp   LDB     ,U
        BEQ     ro_out
        LDB     ,Y
        ANDB    #$7F                    ; less PROC_FLAGS_FROZEN
        DECB                            ; PROC_STATE_RUNNING
        BNE     ro_out
        TST     _break_script,PCR
        BNE     ro_out
        LDX     _pc,PCR
        LDB     ,X+
        STX     _pc,PCR
        STB     _opcode,PCR
        LDA     #$80
        STA     _param_mask,PCR
        ASLB                            ; (opcode & $7F) * 2
        LEAX    _opcode_jump_table,PCR
        ABX
        PSHS    Y                       ; (not every routine keeps it)
        JSR     [,X]
        PULS    Y
        BRA     ro_lp
ro_out  PULS    Y,U,PC
        ENDC

        ENDSECTION
