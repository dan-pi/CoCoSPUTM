; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; calls into banked code (see tools/coco3/banklink.py)
;
; A thunk is   JSR farcall / FCB first block / FDB function.
; farcall records the caller's return address and the bank mapped in the
; code window on the bank stack, puts farret in the caller's return address
; slot, maps the function's bank into slots 1-2 ($2000-$5FFF) and jumps to
; it. The C stack is otherwise exactly as the caller built it. farret maps
; the caller's bank back and returns, keeping D (the return value), U and Y.
;
; Interrupt code must not call banked code (it lives in fixed memory), but
; an interrupt may arrive at any point, so the bank stack is only changed
; with interrupts masked.


MMU_SLOT1       EQU     $FFA1
MMU_SLOT2       EQU     $FFA2
ENTRY           EQU     3
MAX_DEPTH       EQU     48

        SECTION code

farcall         EXPORT
_bank_current   EXPORT
_bank_depth     EXPORT
_bank_map       EXPORT
_zero_low_bss   EXPORT
_far_trace      EXPORT
        IMPORT  s_bss_lo
        IMPORT  l_bss_lo
        IMPORT  s_bss
        IMPORT  l_bss

farcall
        PULS    X                       ; X -> block, function
        PSHS    CC
        ORCC    #$10                    ; (not FIRQ: its code is always mapped, and
        LDB     _bank_depth             ;  the split scroll's can't wait a line)
        CMPB    #MAX_DEPTH
        BLO     fc_ok
        SWI                             ; runaway recursion: a bug
fc_ok   INC     _bank_depth
        LDA     #ENTRY
        MUL
        PSHS    X
        LDX     #bank_stack
        ABX
        LDD     3,S                     ; caller's return address (past CC, X)
        STD     ,X
        LDA     _bank_current
        STA     2,X
        LDD     #farret
        STD     3,S
        PULS    X
        IFDEF   FAR_TRACE               ; debugging: ring of the last 16 targets
        LDB     trace_at                ; (lwasm --define=FAR_TRACE)
        INCB
        ANDB    #15
        STB     trace_at
        LSLB
        PSHS    Y,U
        LDY     1,X
        LDU     #_far_trace
        STY     B,U
        PULS    Y,U
        ENDC
        LDA     ,X                      ; the function's bank
        STA     _bank_current
        STA     MMU_SLOT1
        INCA
        STA     MMU_SLOT2
        PULS    CC
        JMP     [1,X]

farret
        PSHS    D,CC
        ORCC    #$10
        DEC     _bank_depth
        LDB     _bank_depth
        LDA     #ENTRY
        MUL
        LDX     #bank_stack
        ABX
        LDA     2,X
        STA     _bank_current
        STA     MMU_SLOT1
        INCA
        STA     MMU_SLOT2
        LDX     ,X
        PULS    CC,D
        JMP     ,X

; void bank_map(uint8_t first_block): map a bank directly (start-up).
_bank_map
        LDA     3,S
        STA     _bank_current
        STA     MMU_SLOT1
        INCA
        STA     MMU_SLOT2
        RTS

; void zero_low_bss(void): clear all uninitialised data - the main bss and
; the part banklink put in slot 0. CMOC's start-up for Disk BASIC programs
; leaves bss as it finds it, and the loader finds Disk BASIC's memory there.
; Called first thing in main(), before anything is in use (the bank stack
; included: main is not called through a thunk).
_zero_low_bss
        LDX     #s_bss_lo
        LDD     #l_bss_lo
        BSR     zero_run
        LDX     #s_bss
        LDD     #l_bss
zero_run
        CMPD    #0
        BEQ     zl_out
zl_loop CLR     ,X+
        SUBD    #1
        BNE     zl_loop
zl_out  RTS

        ENDSECTION

        SECTION bss
_bank_current   RMB     1
_bank_depth     RMB     1
bank_stack      RMB     ENTRY*MAX_DEPTH
trace_at        RMB     1
_far_trace      RMB     32
        ENDSECTION
