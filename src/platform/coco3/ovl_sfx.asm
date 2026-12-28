; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; DRV_SFX.BIN's entry and chip write (sfx_ovl.c)


        INCLUDE "syms.inc"              ; (fm_write_AT, from the engine's map)
        IFNDEF  OPL_BASE
OPL_BASE        EQU     $FF50
        ENDC

        SECTION start
_sfx_entry      IMPORT
_sfx_reg        EXPORT
_sfx_opll       IMPORT
_sfx_vinst      IMPORT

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

; ---- the envelopes (sfx_ovl.c's play and write_param, by hand) ---------------
_sfx_update     EXPORT
_sfx_slots      IMPORT
_sfx_regs       IMPORT
_sfx_shared_at  IMPORT
_sfx_parse      IMPORT
_sfx_stop_slot  IMPORT
_sfx_note_done  IMPORT
; struct slot: id, priority, 3 channels, the resource
S_RES           EQU     2+3*C_SIZE
S_SIZE          EQU     S_RES+144
; struct chan: state (1 parse, 2 play), voice, place, start, 7, 2 notes
C_NOTES         EQU     11
C_SIZE          EQU     C_NOTES+2*N_SIZE
; struct note
N_STATE         EQU     0               ; (3 sustain, 5 off)
N_BIAS          EQU     1
N_PREINC        EQU     2
N_VALUE         EQU     3
N_ADJUST        EQU     5
N_PLAYTIME      EQU     7
N_SUSTAIN       EQU     9
N_STEPINC       EQU     11
N_STEP          EQU     13
N_COUNTER       EQU     15
N_TIMER         EQU     17
N_SIZE          EQU     19

; sfx_update(): every channel of every effect a step on
_sfx_update
        PSHS    Y,U
        LDU     #_sfx_slots
        LDA     #2
        STA     up_i
up_slot LDA     ,U
        CMPA    #$FF
        BEQ     up_next
        CLR     up_any
        LEAX    2,U
        LDA     #3
        STA     up_j
up_chan LDA     ,X
        BEQ     up_cnx
        INC     up_any
        PSHS    X,U
        CMPA    #1
        BNE     up_play
        PSHS    X                       ; sfx_parse(slot, chan)
        PSHS    U
        LBSR    _sfx_parse
        LEAS    4,S
        BRA     up_cdn
up_play BSR     play
up_cdn  PULS    X,U
up_cnx  LEAX    C_SIZE,X
        DEC     up_j
        BNE     up_chan
        TST     up_any
        BNE     up_next
        PSHS    U
        LBSR    _sfx_stop_slot
        LEAS    2,S
up_next LEAU    S_SIZE,U
        DEC     up_i
        BNE     up_slot
        PULS    Y,U,PC

; play: X = the channel, U = its slot: the record's two notes
play    STX     pl_c
        LDA     1,X
        STA     pl_hw
        LDB     2,X
        CLRA
        ADDD    #S_RES+1
        LEAY    D,U                     ; Y = the note's 5 bytes
        LEAU    C_NOTES,X               ; U = the note
        BSR     note
        LEAY    5,Y
        LEAU    N_SIZE,U
note    LDA     ,Y
        BMI     nt_on
        RTS
nt_on   LDA     N_STATE,U
        CMPA    #3
        BNE     nt_env
        LDD     N_SUSTAIN,U
        SUBD    #1
        STD     N_SUSTAIN,U
        BNE     nt_time
        BRA     nt_done
nt_env  TST     N_PREINC,U
        BEQ     nt_cnt
        LDD     N_VALUE,U
        ADDD    N_ADJUST,U
        STD     N_VALUE,U
nt_cnt  LDD     N_COUNTER,U
        ADDD    N_STEPINC,U
        CMPD    N_STEP,U
        BLO     nt_same
        SUBD    N_STEP,U
        LDX     N_VALUE,U
        LEAX    1,X
        TST     N_ADJUST,U
        BPL     nt_up
        LEAX    -2,X
nt_up   STX     N_VALUE,U
nt_same STD     N_COUNTER,U
        LDB     N_VALUE+1,U
        LDA     N_BIAS,U
        BEQ     nt_wr
        PSHS    B
        SUBA    ,S+
        TFR     A,B
nt_wr   LDA     ,Y
        ANDA    #7
        CMPA    #6
        BHS     nt_tick
        BSR     param
nt_tick LDD     N_TIMER,U
        SUBD    #1
        STD     N_TIMER,U
        BNE     nt_time
nt_done LDX     pl_c                    ; sfx_note_done(chan, note, bytes)
        PSHS    Y,U
        PSHS    Y
        PSHS    X,U
        LBSR    _sfx_note_done
        LEAS    6,S
        PULS    Y,U
        LDA     N_STATE,U
        CMPA    #5
        BEQ     nt_rts
nt_time LDA     ,Y                      ; a time limit too?
        BITA    #$20
        BEQ     nt_rts
        LDD     N_PLAYTIME,U
        SUBD    #1
        STD     N_PLAYTIME,U
        BNE     nt_rts
        LDX     pl_c
        LDA     2,X
        ADDA    #11
        STA     2,X
        LDA     #1
        STA     ,X
nt_rts  RTS

; param: the voice's parameter A (0-5) is B: the OPL's register, or on the
; YM2413 what sfx_ovl.c's opll_pitch and opll_operator make of it
param   STA     w_p
        CMPA    #1                      ; (the feedback: bits 1-3)
        BNE     wp_v
        ASLB
wp_v    STB     w_v
        LDX     #t_param
        ASLA
        ASLA
        LEAX    A,X                     ; base, operator (-1: the voice), mask's complement
        LDB     pl_hw
        LDA     1,X
        BMI     wp_reg
        ASLB
        PSHS    X,A
        ADDB    ,S+
        LDX     #t_op
        LDB     B,X
        PULS    X
wp_reg  ADDB    ,X
        STB     w_r
        LDA     2,X
        LDX     #_sfx_regs
        ABX
        ANDA    ,X
        ORA     w_v
        STA     ,X
        TFR     A,B
        TST     _sfx_opll
        BNE     ym
        LDA     w_r
        LBRA    sr_opl

ym      LDA     w_p
        LBEQ    ym_f
        LDX     #_sfx_vinst
        LDB     pl_hw
        LDA     B,X                     ; 0 = user instrument, 1..15 = ROM
        BNE     ym_rom
        LDX     _sfx_shared_at
        LDA     #1
        STA     3,X                     ; the user instrument is changed
        LDA     w_p
        CMPA    #2
        BLO     ym_3
        BEQ     ym_vol
        CMPA    #4                      ; mod TL: clamp in additive mode (CNT=1)
        BNE     ym_uop
        LDX     #_sfx_regs+$C0
        LDB     pl_hw
        LDA     B,X
        BITA    #1
        BEQ     ym_uop
        LDB     w_v
        ANDB    #$3F
        CMPB    #$24
        BHS     ym_uop
        LDA     w_v
        ANDA    #$C0
        ORA     #$24
        TFR     A,B
ym_uop  LDA     w_p
        LDX     #t_ymreg-3
        LDA     A,X
        JMP     fm_write_AT
ym_rom  LDA     w_p
        CMPA    #2
        BNE     ym_rts                  ; ROM instrument: only volume ($30+v)
        LDA     B,X                     ; (re-read inst << 4)
        ASLA
        ASLA
        ASLA
        ASLA
        PSHS    A
        LDB     w_v
        ANDB    #$3F
        LSRB
        LSRB
        ORB     ,S+
        LDA     #$30
        ADDA    pl_hw
        JMP     fm_write_AT
ym_rts  RTS
ym_vol  ANDB    #$3F                    ; the carrier's level: the voice's volume
        LSRB
        LSRB
        LDA     #$30
        ADDA    pl_hw
        JSR     fm_write_AT
; register 3: the carrier's scaling, both waveforms, the feedback
ym_3    LDX     #_sfx_regs+$C0
        LDB     pl_hw
        ABX
        LDA     ,X                      ; regs[C0 + voice]
        LSRA
        ANDA    #7
        STA     w_v
        LDX     #t_op
        ASLB
        LDB     B,X                     ; the modulator's offset
        LDX     #_sfx_regs+$40
        ABX
        LDA     3,X
        ANDA    #$C0
        ORA     w_v
        STA     w_v
        LEAX    $A0,X                   ; regs[E0 + it]
        LDA     3,X
        ANDA    #1
        ASLA
        PSHS    A
        LDA     ,X
        ANDA    #1
        ORA     ,S+
        ASLA
        ASLA
        ASLA
        ORA     w_v
        TFR     A,B
        LDA     #3
        JMP     fm_write_AT
; the pitch: half the OPL's F-number, the same block and key
ym_f    LDX     #_sfx_regs+$A0
        LDB     pl_hw
        ABX
        LDA     $10,X                   ; regs[B0 + voice]
        LDB     ,X
        ANDA    #$3F
        LSRA
        RORB                            ; A = key, block, F bit 8; B = the rest
        PSHS    A
        LDA     #$10
        ADDA    pl_hw
        JSR     fm_write_AT
        PULS    B
        LDA     #$20
        ADDA    pl_hw
        JMP     fm_write_AT

; base register, operator, the bits kept, -
t_param         FCB     $A0,$FF,$00,0,$C0,$FF,$F1,0,$40,1,$C0,0
                FCB     $20,1,$F0,0,$40,0,$C0,0,$20,0,$F0,0
t_op            FCB     0,3,1,4,2,5,8,11,9,12,10,13,16,19,17,20,18,21
t_ymreg         FCB     1,2,0           ; parameters 3-5
up_i            RMB     1
up_j            RMB     1
up_any          RMB     1
pl_c            RMB     2
pl_hw           RMB     1
w_p             RMB     1
w_v             RMB     1
w_r             RMB     1
        ENDSECTION
