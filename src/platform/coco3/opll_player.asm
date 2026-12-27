; SPUTM-CoCo - SCUMM v3 AdLib music on the SuperSprite FM+ (YM2413),
; played from the game's own track as it goes
;
; The SCUMM games' AdLib music is one MIDI-style track. adlibsound.py
; (the reference: its Player class does exactly this) puts a 32-byte header
; in front, big-endian:
;   +0  steps per 1/60 s frame, x 256   +2  flags: 1 loops, 2 native,
;       4 drums (rhythm mode; channels 0-5 for the notes)
;   +3  delays >> this (native)         +4  steps before the first event
;   +5  the loop's start in the track   +7  steps before the loop's event
;   +8  the YM2413 user instrument (registers 0-7)
;   +16 per MIDI channel 0-15: its YM2413 instrument << 4 | volume
;   +32 per MIDI channel: its drum's bit in register $0E (bass drum, snare,
;       tom, cymbal, hi-hat, as Player_AD), set on a note on, cleared on a
;       note off; 0: no drum
;   +48 the track: an event, then (delay, event) pairs, to FF 2F; its tempo
;       events (FF 51 03) hold the new step
; Native (Loom, Indy 3: ScummVM's Player_AD): the volume is the header's,
; notes an octave lower than MIDI's, a delay that shifts to 0 is 1.
; Otherwise (the v4 games, as MIDI): the volume from the note's velocity.
; Each frame the countdown to the next event drops by a frame's ticks;
; when it runs out the events due are done:
;   note on    a YM2413 channel: the one with this note already (restruck),
;              else a free one, else the next in turn; instrument and volume
;              (velocity / 8), F-number, block and key on
;   note off   that channel's key off (it releases)
;   the rest   skipped (controllers, programs, pitch bend, sysex, meta)
; At the end the notes still on are let go, and it starts again or stops.
;
; The resource is reached through slots 5 and 6 ($A000-$DFFF), borrowed for
; the tick and put back; the window moves on a block when the read point
; passes $C000, so a track may be any length.
; Calls (IRQ masked): adlib_begin (A = first block, X = offset in it),
; adlib_tick (Z set when it has ended), adlib_silence.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

MMU_SLOT5       EQU     $FFA5
MMU_SLOT6       EQU     $FFA6
WIN             EQU     $A000
WIN_END         EQU     $C000
HEADER          EQU     48
TRANSPOSE       EQU     12              ; native note 31 is MIDI's 19
NVOICE          EQU     9

        SECTION code

adlib_begin     EXPORT
adlib_tick      EXPORT
adlib_silence   EXPORT
        IFDEF   OPL_DRV
; a YMF262 (or any OPL2/3) on the Multi-Pak interface: this overlay is the same
; player with the OPL's registers (DRV_OPL.BIN). Ports: address (and status),
; data. The two chips' registers, as the code below uses them:
        IFNDEF  OPL_BASE
OPL_BASE        EQU     $FF50
        ENDC
OPL_ADDR        EQU     OPL_BASE
OPL_DATAP       EQU     OPL_BASE+1
R_LO            EQU     $A0             ; F-number low
R_KEY           EQU     $B0             ; key on, block, F-number high
KEYBIT          EQU     $20
RHY_REG         EQU     $BD
RHY_OFF         EQU     $BD20
        INCLUDE "syms.inc"              ; (_opl_mpi_AT: the engine's)
        ELSE
        IFDEF   DRV_OVERLAY
        INCLUDE "syms.inc"              ; (the engine's, from its map: an overlay)
fm_write        EQU     fm_write_AT
        ELSE
fm_write        IMPORT
        ENDC
R_LO            EQU     $10             ; (the YM2413's)
R_KEY           EQU     $20
KEYBIT          EQU     $10
RHY_REG         EQU     $0E
RHY_OFF         EQU     $0E20
        ENDC
adlib_notes     IMPORT

        IFDEF   SFX_OVL
sfx_sh          EQU     _sfx_shared_AT  ; +0 voices (bits), +2 top, +3 dirty
; owned: Z clear if voice Y is an effect's; all registers kept
owned   PSHS    D,X
        TFR     Y,D
        ASLB
        LDX     #ow_bits
        LDD     B,X
        ANDA    sfx_sh
        ANDB    sfx_sh+1
        PSHS    A
        ORB     ,S+
        PULS    D,X,PC
ow_bits FDB     1,2,4,8,16,32,64,128,256
        ENDC

; ---- mapping ------------------------------------------------------------------
map_in  LDA     MMU_SLOT5
        ANDA    #$3F
        STA     sv5
        LDA     MMU_SLOT6
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        STA     sv6
        LDA     ad_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        RTS

map_out LDA     sv5
        STA     MMU_SLOT5
        LDA     sv6
        STA     MMU_SLOT6
        RTS

; norm: X past the first block of the window -> the window on a block
norm    CMPX    #WIN_END
        BLO     no_ok
        LEAX    -$2000,X
        INC     ad_blk
        LDA     ad_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        BRA     norm
no_ok   RTS

; vlq: D = the variable-length number at X (16 bits kept); X past it
vlq     CLR     vq
        CLR     vq+1
vq_lp   LDB     ,X+
        PSHS    B
        LDD     vq                      ; vq <<= 7: (vq << 8) >> 1
        TFR     B,A
        CLRB
        LSRA
        RORB
        STD     vq
        LDB     ,S
        ANDB    #$7F
        ORB     vq+1
        STB     vq+1
        PULS    B
        TSTB
        BMI     vq_lp
        LDD     vq
        RTS

        IFDEF   OPL_DRV
; ---- adlib_begin (OPL): A = block, X = offset of the TRACK in it; the header
; (adlibsound.convert's) is nb_hdr, from adlib_native ---------------------------
adlib_begin
        PSHS    Y,U
        STA     ad_blk
        TFR     X,D
        ANDA    #$1F
        ADDD    #WIN
        TFR     D,X
        LBSR    map_in
        LBSR    norm
        STX     ad_base
        STX     ad_x
        LDA     ad_blk
        STA     ad_bblk
        LDX     #nb_hdr
        LDD     ,X
        STD     ad_step
        LDA     2,X
        STA     ad_flags
        LDA     3,X
        STA     ad_shift
        LDB     4,X
        CLRA
        STD     ad_rem
        CLR     ad_rem+2
        LDD     5,X
        STD     ad_loop
        LDA     7,X
        STA     ad_llead
        LDU     #ad_chan
        LDB     #32
ab_ch   LDA     16,X
        STA     ,U+
        LEAX    1,X
        DECB
        BNE     ab_ch
        LDA     #$01                    ; waveform select on
        LDB     #$20
        JSR     fm_write
        LDA     #$08
        CLRB
        JSR     fm_write
        LDD     #RHY_REG*256            ; rhythm off, depths 0
        JSR     fm_write
        LDY     #0
ab_v    TFR     Y,D                     ; every voice keyed off, no patch
        TFR     B,A
        ADDA    #R_KEY
        CLRB
        JSR     fm_write
        LDA     #$FF
        STA     vc_ch,Y
        STA     vc_ins,Y
        LEAY    1,Y
        CMPY    #NVOICE
        BNE     ab_v
        CLR     ad_steal
        CLR     ad_rhy
        LDD     #NVOICE
        STD     ad_nv
        LDA     ad_flags
        BITA    #4
        BEQ     ab_nr
        LDD     #6
        STD     ad_nv
        LBSR    opl_rhythm
ab_nr   CLR     ad_run
        CLR     ad_done
        LBSR    map_out
        PULS    Y,U,PC

; fm_write: OPL register A = value B (3.3 us after the register, 23 us after
; the value); trashes A
fm_write
        PSHS    A                       ; the register
        LDA     $FF7F
        PSHS    A                       ; the slot select
        LDA     _opl_mpi_AT
        BEQ     fw_reg
        STA     $FF7F                   ; (a MEGAmini: its virtual slot)
fw_reg  LDA     1,S
        STA     OPL_ADDR
        NOP
        NOP
        NOP
        NOP
        NOP
        NOP
        STB     OPL_DATAP
        LDA     #20
fw_wait DECA
        BNE     fw_wait
        TST     _opl_mpi_AT
        BEQ     fw_out
        LDA     ,S
        STA     $FF7F
fw_out  PULS    A
        PULS    A,PC

; opl_op: A = an operator's offset, Y -> its chr, ksl/tl, ar/dr, sl/rr, wave
opl_op  STA     op_o
        ADDA    #$20
        LDB     ,Y
        JSR     fm_write
        LDA     op_o
        ADDA    #$40
        LDB     1,Y
        JSR     fm_write
        LDA     op_o
        ADDA    #$60
        LDB     2,Y
        JSR     fm_write
        LDA     op_o
        ADDA    #$80
        LDB     3,Y
        JSR     fm_write
        LDA     op_o
        ADDA    #$E0
        LDB     4,Y
        JSR     fm_write
        RTS

; opl_inst: voice Y gets the patch of channel t_ch, unless it has it
opl_inst
        PSHS    X,Y
        LDX     #ad_chan
        LDB     t_ch
        LDA     B,X
        LSRA
        LSRA
        LSRA
        LSRA
        CMPA    vc_ins,Y
        BEQ     oi_rt
        STA     vc_ins,Y
        LDB     #16
        MUL
        LDX     #nb_pt
        LEAX    D,X                     ; X -> the patch
        TFR     Y,D
        STB     op_v
        LDY     #opl_ops
        LDA     B,Y                     ; the voice's modulator operator
        STA     op_m
        LEAY    3,X
        LBSR    opl_op
        LDA     op_m
        ADDA    #3                      ; and its carrier
        LEAY    8,X
        LBSR    opl_op
        LDA     op_v
        ADDA    #$C0
        LDB     2,X                     ; feedback, connection
        JSR     fm_write
oi_rt   PULS    X,Y,PC

; opl_rhythm: the drums' voices (6-8) get their pitches, the mode goes on,
; and each drum channel's patch its operator(s)
opl_rhythm
        LDX     #rh_setup
or_lp   LDA     ,X+
        LDB     ,X+
        JSR     fm_write
        CMPX    #rh_setup+14
        BNE     or_lp
        CLR     op_c
or_ch   LDX     #ad_drum
        LDB     op_c
        LDA     B,X
        LBEQ    or_nx
        STA     op_b
        LDX     #ad_chan
        LDA     B,X
        LSRA
        LSRA
        LSRA
        LSRA
        LDB     #16
        MUL
        LDX     #nb_pt
        LEAY    D,X                     ; Y -> the patch
        LDA     op_b
        BITA    #$10                    ; bass drum: voice 6's two operators
        BEQ     or_sd
        LEAY    3,Y
        LDA     #$10
        LBSR    opl_op
        LEAY    5,Y
        LDA     #$13
        LBSR    opl_op
        LEAY    -8,Y
        LDA     #$C6
        LDB     2,Y
        JSR     fm_write
        BRA     or_nx
or_sd   LDA     op_b
        BITA    #$08                    ; snare: voice 7's carrier
        BEQ     or_tm
        LEAY    8,Y
        LDA     #$14
        LBSR    opl_op
        BRA     or_nx
or_tm   LDA     op_b
        BITA    #$04                    ; tom: voice 8's modulator
        BEQ     or_cy
        LEAY    3,Y
        LDA     #$12
        LBSR    opl_op
        BRA     or_nx
or_cy   LDA     op_b
        BITA    #$02                    ; cymbal: voice 8's carrier
        BEQ     or_hh
        LEAY    8,Y
        LDA     #$15
        LBSR    opl_op
        BRA     or_nx
or_hh   LEAY    3,Y                     ; hi-hat: voice 7's modulator
        LDA     #$11
        LBSR    opl_op
or_nx   INC     op_c
        LDA     op_c
        CMPA    #16
        LBNE    or_ch
        RTS

; each voice's modulator operator (its carrier is 3 on)
opl_ops         FCB     $00,$01,$02,$08,$09,$0A,$10,$11,$12
; the rhythm voices' pitches (not keyed), then rhythm mode on
rh_setup        FCB     $A6,$50,$B6,$09,$A7,$C0,$B7,$09,$A8,$C0,$B8,$09,$BD,$20

        ELSE
; ---- adlib_begin: A = block, X = offset of the resource ---------------------
adlib_begin
        PSHS    Y,U
        STA     ad_blk
        TFR     X,D
        ANDA    #$1F
        ADDD    #WIN
        TFR     D,X
        LBSR    map_in
        LBSR    norm
        LDD     ,X                      ; the header
        STD     ad_step
        LDA     2,X
        STA     ad_flags
        LDA     3,X
        STA     ad_shift
        LDB     4,X
        CLRA
        STD     ad_rem                  ; (the track starts with an event)
        CLR     ad_rem+2
        LDD     5,X
        STD     ad_loop
        LDA     7,X
        STA     ad_llead
        LDU     #ad_chan
        LDB     #32
ab_ch   LDA     16,X                    ; (ad_drum follows ad_chan)
        STA     ,U+
        LEAX    1,X
        DECB
        BNE     ab_ch
        LEAX    -32,X
        LDY     #0                      ; the user instrument: registers 0-7
ab_us   TFR     Y,D
        TFR     B,A
        LDB     8,X
        JSR     fm_write
        LEAX    1,X
        LEAY    1,Y
        CMPY    #8
        BNE     ab_us
        LEAX    HEADER-8,X
        STX     ad_base                 ; (the track's start)
        LDA     ad_blk
        STA     ad_bblk
        STX     ad_x
        LDY     #0
ab_v
        IFDEF   SFX_OVL
        LBSR    owned
        BNE     ab_skip
        ENDC
        TFR     Y,D                     ; every channel keyed off, silent
        TFR     B,A
        ADDA    #$20
        CLRB
        JSR     fm_write
        TFR     Y,D
        TFR     B,A
        ADDA    #$30
        LDB     #$0F
        JSR     fm_write
ab_skip LDA     #$FF
        STA     vc_ch,Y
        LEAY    1,Y
        CMPY    #NVOICE
        BNE     ab_v
        CLR     ad_steal
        CLR     ad_rhy                  ; drums: rhythm mode, its pitches set
        LDD     #NVOICE
        STD     ad_nv
        LDA     ad_flags
        BITA    #4
        BEQ     ab_nr
        LDD     #6
        STD     ad_nv
        LDX     #rsetup
ab_rs   LDA     ,X+
        LDB     ,X+
        JSR     fm_write
        CMPX    #rsetup+20
        BNE     ab_rs
ab_nr
        IFDEF   SFX_OVL
        LDA     ad_nv+1
        DECA
        STA     sfx_sh+2
        CLR     sfx_sh+3
        LDX     ad_base
        LEAX    8-HEADER,X              ; the user instrument, to put back
        LDU     #ad_user
        LDB     #8
ab_uc   LDA     ,X+
        STA     ,U+
        DECB
        BNE     ab_uc
        ENDC
        CLR     ad_run
        CLR     ad_done
        LBSR    map_out
        PULS    Y,U,PC

        ENDC

; ---- adlib_tick: one frame; Z set when the music is over ---------------------
adlib_tick
        PSHS    Y,U
        LDA     ad_done
        LBNE    at_over
        IFDEF   SFX_OVL
        LDY     #0                      ; an effect's voice is no note's now
at_ow   LBSR    owned
        BEQ     at_on
        LDA     #$FF
        STA     vc_ch,Y
at_on   LEAY    1,Y
        CMPY    #NVOICE
        BNE     at_ow
        LDD     sfx_sh
        BNE     at_us
        LDA     sfx_sh+3                ; the effects are done: our instrument back
        BEQ     at_us
        CLR     sfx_sh+3
        LDX     #ad_user
        CLRA
at_ur   LDB     ,X+
        PSHS    A,X
        JSR     fm_write
        PULS    A,X
        INCA
        CMPA    #8
        BNE     at_ur
at_us
        ENDC
        LBSR    map_in
        LDX     ad_x
        LDD     ad_rem+1                ; rem -= step (16.8)
        SUBD    ad_step
        STD     ad_rem+1
        LDA     ad_rem
        SBCA    #0
        STA     ad_rem
at_lp   LDA     ad_rem                  ; rem <= 0: an event is due
        BMI     at_ev
        BNE     at_out
        LDD     ad_rem+1
        BNE     at_out
at_ev   LBSR    event
        BNE     at_dl
        LBSR    all_off                 ; the end
        LDA     ad_flags
        BITA    #1
        BNE     at_loop
        BITA    #4
        BEQ     at_nd
        CLR     ad_rhy                  ; the drums off
        LDD     #RHY_OFF
        JSR     fm_write
at_nd   INC     ad_done
        IFDEF   SFX_OVL
        LDA     #8
        STA     sfx_sh+2
        ENDC
        BRA     at_out
at_loop LDA     ad_bblk                 ; to the loop's start
        STA     ad_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        LDX     ad_base
        LDD     ad_loop
        LEAX    D,X
        LBSR    norm
        LDB     ad_llead
        CLRA
        BRA     at_add
at_dl   LBSR    norm
        LBSR    delay                   ; the delay to the next event
at_add  ADDD    ad_rem                  ; rem += delay << 8
        STD     ad_rem
        BRA     at_lp
at_out  STX     ad_x
        LBSR    map_out
        LDA     ad_done
at_over PULS    Y,U
        TSTA
        BEQ     at_nz
        CLRA                            ; over: Z set
        RTS
at_nz   LDA     #1                      ; Z clear
        RTS

; delay: D = the delay at X, >> ad_shift (one that shifts to 0 from not 0
; is 1); X past it
delay   LBSR    vlq
        LDA     ad_shift
        STA     t_sh
        LDD     vq
dl_lp   TST     t_sh
        BEQ     dl_dn
        LSRA
        RORB
        DEC     t_sh
        BRA     dl_lp
dl_dn   CMPD    #0
        BNE     dl_rt
        LDD     vq
        BEQ     dl_rt
        LDD     #1
dl_rt   RTS

; event: the event at X; Z set at the track's end
event   LBSR    norm
        LDB     ,X
        BPL     ev_run
        LEAX    1,X
        CMPB    #$F0
        BHS     ev_sys
        STB     ad_run
        BRA     ev_go
ev_run  LDB     ad_run
ev_go   TFR     B,A
        ANDA    #$F0
        ANDB    #$0F
        CMPA    #$90
        BNE     ev_n9
        LDA     ad_flags                ; (native: every 9x is a note on)
        BITA    #2
        BNE     ev_on
        TST     1,X
        BEQ     ev_off
ev_on   LBSR    note_on
        BRA     ev_2
ev_n9   CMPA    #$80
        BNE     ev_n8
ev_off  LBSR    note_off
        BRA     ev_2
ev_n8   CMPA    #$C0
        BEQ     ev_1
        CMPA    #$D0
        BEQ     ev_1
ev_2    LEAX    2,X
        BRA     ev_ok
ev_1    LEAX    1,X
ev_ok   ANDCC   #$FB                    ; Z clear: go on
        RTS
ev_sys  CMPB    #$FF
        BNE     ev_sx
        LDA     ,X+                     ; meta: type, length, data
        PSHS    A
        LBSR    vlq
        PSHS    D
        LDA     2,S
        CMPA    #$51                    ; tempo: the new step
        BNE     ev_m1
        LDD     ,X
        STD     ad_step
ev_m1   PULS    D
        LEAX    D,X
        PULS    A
        CMPA    #$2F
        BEQ     ev_end
        BRA     ev_ok
ev_sx   LBSR    vlq                     ; sysex: length, data
        LEAX    D,X
        BRA     ev_ok
ev_end  ORCC    #$04                    ; Z set: the end
        RTS

; note_on: B = MIDI channel, X -> note, velocity
note_on PSHS    X
        STB     t_ch
        LDX     #ad_drum
        LDA     B,X
        LDX     ,S
        TSTA                            ; a drum: its bit in register $0E
        BEQ     no_mel
        ORA     ad_rhy
        STA     ad_rhy
        ORA     #$20
        TFR     A,B
        LDA     #RHY_REG
        JSR     fm_write
        PULS    X,PC
no_mel  LDA     ,X
        STA     t_note
        CLR     t_vol                   ; native: the header's volume
        LDA     ad_flags
        BITA    #2
        BNE     no_vel
        LDA     1,X                     ; else 15 - velocity / 8
        LSRA
        LSRA
        LSRA
        NEGA
        ADDA    #15
        STA     t_vol
no_vel
        LDY     #0                      ; this note already on?
no_f1   LDA     vc_ch,Y
        CMPA    t_ch
        BNE     no_n1
        LDA     vc_note,Y
        CMPA    t_note
        BEQ     no_got
no_n1   LEAY    1,Y
        CMPY    ad_nv
        BNE     no_f1
        LDY     #0                      ; a free one?
no_f2
        IFDEF   SFX_OVL
        LBSR    owned
        BNE     no_n2
        ENDC
        LDA     vc_ch,Y
        CMPA    #$FF
        BEQ     no_got
no_n2   LEAY    1,Y
        CMPY    ad_nv
        BNE     no_f2
        LDB     ad_steal                ; the next in turn
        CLRA
        TFR     D,Y
        INCB
        CMPB    ad_nv+1
        BNE     no_st
        CLRB
no_st   STB     ad_steal
        IFDEF   SFX_OVL
        LBSR    owned                   ; an effect's: the note is dropped
        BEQ     no_got
        PULS    X,PC
        ENDC
no_got  LDA     vc_ch,Y
        CMPA    #$FF
        BEQ     no_fr
        TFR     Y,D                     ; busy: key off first (restrike)
        TFR     B,A
        ADDA    #R_KEY
        CLRB
        JSR     fm_write
no_fr
        IFDEF   OPL_DRV
        LBSR    opl_inst                ; its patch, if the voice has another
        ELSE
        LDX     #ad_chan                ; instrument and volume
        LDB     t_ch
        LDB     B,X
        ORB     t_vol
        PSHS    B
        TFR     Y,D
        TFR     B,A
        ADDA    #$30
        PULS    B
        JSR     fm_write
        ENDC
        LBSR    pitch                   ; F-number, block
        CLRA
        LSLB
        ROLA
        LDX     #adlib_notes
        LEAX    D,X
        TFR     Y,D
        TFR     B,A
        ADDA    #R_LO
        LDB     1,X
        JSR     fm_write
        TFR     Y,D
        TFR     B,A
        ADDA    #R_KEY
        LDB     ,X
        ORB     #KEYBIT
        JSR     fm_write
        LDA     t_ch
        STA     vc_ch,Y
        LDA     t_note
        STA     vc_note,Y
        PULS    X,PC

; pitch: B = the table index for t_note (native: an octave down, from 0)
pitch   LDB     t_note
        LDA     ad_flags
        BITA    #2
        BEQ     pi_rt
        SUBB    #TRANSPOSE
        BCC     pi_rt
        CLRB
pi_rt   RTS

; note_off: B = MIDI channel, X -> note
note_off
        PSHS    X
        STB     t_ch
        LDA     ,X
        STA     t_note
        CLR     t_hit
        BSR     off_one
        TST     t_hit
        BNE     nf_out
        LDX     #ad_drum                ; none: a drum's bit off
        LDB     t_ch
        LDA     B,X
        BEQ     nf_out
        COMA
        ANDA    ad_rhy
        STA     ad_rhy
        ORA     #$20
        TFR     A,B
        LDA     #RHY_REG
        JSR     fm_write
nf_out  PULS    X,PC

; off_one: the channel playing t_ch/t_note, if one, keyed off
off_one LDY     #0
oo_lp   LDA     vc_ch,Y
        CMPA    t_ch
        BNE     oo_nx
        LDA     vc_note,Y
        CMPA    t_note
        BEQ     oo_got
oo_nx   LEAY    1,Y
        CMPY    ad_nv
        BNE     oo_lp
        RTS
oo_got  LBSR    pitch
        CLRA
        LSLB
        ROLA
        LDX     #adlib_notes
        LDB     D,X                     ; (the high byte: block, F-number bit 8)
        TFR     Y,X
        PSHS    B
        TFR     X,D
        TFR     B,A
        ADDA    #R_KEY
        PULS    B
        JSR     fm_write
        LDA     #$FF
        STA     vc_ch,Y
        LDA     #1
        STA     t_hit
        RTS

; all_off: every note still on let go (in channel order, as the reference)
all_off PSHS    X
        LDU     #0
ao_lp   LDA     vc_ch,U
        CMPA    #$FF
        BEQ     ao_nx
        STA     t_ch
        LDA     vc_note,U
        STA     t_note
        PSHS    U
        BSR     off_one
        PULS    U
ao_nx   LEAU    1,U
        CMPU    ad_nv
        BNE     ao_lp
        PULS    X,PC

; ---- adlib_silence: every channel keyed off, the music over ---------------------
adlib_silence
        PSHS    Y
        LDY     #0
as_lp
        IFDEF   SFX_OVL
        LBSR    owned
        BNE     as_skip
        ENDC
        TFR     Y,D
        TFR     B,A
        ADDA    #R_KEY
        CLRB
        JSR     fm_write
as_skip LDA     #$FF
        STA     vc_ch,Y
        LEAY    1,Y
        CMPY    #NVOICE
        BNE     as_lp
        IFDEF   SFX_OVL
        LDD     #RHY_OFF
        JSR     fm_write
        LDA     #8
        STA     sfx_sh+2
        ENDC
        LDA     #1
        STA     ad_done
        PULS    Y,PC

        IFNDEF  OPL_DRV
; rhythm mode: the drums' pitches and volumes, then the mode on
rsetup          FCB     $16,$20,$17,$50,$18,$C0,$26,$05,$27,$05
                FCB     $28,$01,$36,$02,$37,$22,$38,$22,$0E,$20
        ENDC

        IFDEF   DRV_OVERLAY
; ---- adlib_native: the game's own AdLib resource, converted as it starts ------
; A = block, X = offset of the SOUND RESOURCE (as loaded from the LFL file:
; the PCjr block, whose first word is its size, then the AdLib block).
; Does adlibsound.convert's work in place (the reference; its header and
; mapping are the spec): the OPL2 patches (+23, 16 bytes each, 8 at most) go
; to nb_pt, the track (+151) is walked once to count each MIDI channel's
; notes and to rewrite its tempo events, each instrument gets the nearest of
; the YM2413's 15 ROM instruments, the user slot goes to the worst-matching
; most-used one, and the 48-byte header is written over the patches, just
; before the track (+103). The block's +6 becomes $81 (converted: played
; again as it is). Then adlib_begin. A = 1 if it plays, else 0 (not music).
; B = 0 on the way in: only whether it is music (A = 1 or 0), nothing done.
        IFDEF   GAME_LOOM
SHIFT           EQU     2
        ELSE
SHIFT           EQU     1
        ENDC
adlib_native    EXPORT
adlib_native
        PSHS    Y,U
        STB     nb_dry
        STA     ad_blk
        TFR     X,D
        ANDA    #$1F
        ADDD    #WIN
        TFR     D,X
        LBSR    map_in
        LBSR    norm
        LDB     ,X                      ; past the PCjr block (little-endian size)
        LDA     1,X
        LEAX    D,X
        LBSR    norm
        LDA     ad_blk
        STA     nb_ablk
        STX     nb_ax
        LDA     6,X
        CMPA    #$80
        BEQ     nb_t1
        CMPA    #$81
        LBNE    nb_fail                 ; not music
nb_t1   TST     nb_dry                  ; (B = 0 on the way in: only ask)
        BNE     nb_t2
        LBSR    map_out
        LDA     #1
        PULS    Y,U,PC
nb_t2
        IFDEF   OPL_DRV
        LDA     7,X
        STA     nb_ticks
        LDA     8,X
        STA     nb_once
        LDD     9,X
        EXG     A,B
        STD     nb_lp
        LDB     14,X
        CMPB    #8
        BLS     nb_n8
        LDB     #8
nb_n8   STB     nb_n
        LBSR    nb_copy                 ; (every time: the patches are played from there)
        LDA     6,X
        CMPA    #$80
        BNE     nb_hd                   ; its tempos done before
        LEAX    151,X
        LBSR    norm
        LBSR    nb_walkrt
        LDA     nb_ablk
        STA     ad_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        LDX     nb_ax
        LDA     #$81
        STA     6,X
nb_hd   CLR     nb_user
        LDX     #nb_hdr                 ; the header in the driver's own memory
        LBSR    nb_mkhdr
        LDA     nb_ablk
        STA     ad_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        LDX     nb_ax
        LEAX    151,X                   ; the track
        LBSR    norm
        STX     nb_hx
        LDA     ad_blk
        STA     nb_hblk
        LBRA    nb_go
        ELSE
        LDA     6,X
        CMPA    #$81
        LBEQ    nb_pos                  ; done before
        LDA     7,X
        STA     nb_ticks
        LDA     8,X
        STA     nb_once
        LDD     9,X                     ; the loop's start (little-endian) -> big
        EXG     A,B
        STD     nb_lp
        LDB     14,X
        CMPB    #8
        BLS     nb_n8
        LDB     #8
nb_n8   STB     nb_n
        LBSR    nb_copy
; -- the track: events then delays; notes counted, tempos rewritten
nb_walk LEAX    151,X
        LBSR    norm
        LBSR    nb_walkrt
; -- each instrument's nearest YM2413 ROM instrument
        LBRA    nm_start
        ENDC
nb_copy LDU     #nb_cnt                 ; no notes yet
        LDB     #16
nb_z    CLR     ,U+
        DECB
        BNE     nb_z
        TST     nb_n
        BEQ     nc_rt
        LEAU    15,X                    ; the instruments' MIDI channels (-1)
        LDY     #nb_pch
        LDB     nb_n
nb_c1   LDA     ,U+
        DECA
        STA     ,Y+
        DECB
        BNE     nb_c1
        LEAU    23,X                    ; their patches
        LDY     #nb_pt
        LDA     nb_n
        LSLA
        LSLA
        LSLA
        LSLA
        TFR     A,B
nb_c2   LDA     ,U+
        STA     ,Y+
        DECB
        BNE     nb_c2
nc_rt   RTS
; nb_walkrt: X at the track's start
nb_walkrt
        CLR     nb_run
        LDD     #0
        STD     nb_ev
nw_lp   LBSR    norm
        LDB     ,X
        BPL     nw_rs
        LEAX    1,X
        CMPB    #$F0
        BHS     nw_sys
        STB     nb_run
        BRA     nw_go
nw_rs   LDB     nb_run
nw_go   TFR     B,A
        ANDA    #$F0
        ANDB    #$0F
        CMPA    #$90
        BNE     nw_n9
        LDU     #nb_cnt                 ; (native: every 9x is a note on)
        LDA     B,U
        CMPA    #127
        BHS     nw_2
        INCA
        STA     B,U
nw_2    LEAX    2,X
        BRA     nw_dl
nw_n9   CMPA    #$C0
        BEQ     nw_1
        CMPA    #$D0
        BEQ     nw_1
        BRA     nw_2
nw_1    LEAX    1,X
nw_dl   LBSR    vlq                     ; the delay
        LDD     nb_ev
        ADDD    #1
        STD     nb_ev
        BNE     nw_lp                   ; (65535 events: a runaway)
        BRA     nw_done
nw_sys  CMPB    #$FF
        BNE     nw_sx
        LDA     ,X+                     ; meta: type, length, data
        PSHS    A
        LBSR    vlq
        PSHS    D
        LDA     2,S
        CMPA    #$51
        BNE     nw_m1
        LDD     ,S
        CMPD    #3
        BNE     nw_m1
        LBSR    nb_tempo
nw_m1   PULS    D
        LEAX    D,X
        PULS    A
        CMPA    #$2F
        BEQ     nw_done
        BRA     nw_dl
nw_sx   LBSR    vlq                     ; sysex
        LEAX    D,X
        BRA     nw_dl
nw_done RTS
        IFNDEF  OPL_DRV
nm_start
        CLR     nb_i
nm_lp   LDA     nb_i
        CMPA    nb_n
        LBHS    nm_end
        LBSR    nb_pp                   ; Y -> its patch
        LBSR    nb_opll
        LDD     #$FFFF
        STD     nb_best
        CLR     nb_k
nm_k    LDX     #nb_o
        LDA     nb_k
        LDB     #8
        MUL
        LDY     #opll_rom
        LEAY    D,Y
        LBSR    nb_dist
        CMPD    nb_best
        BHS     nm_nx
        STD     nb_best
        LDA     nb_k
        STA     nb_bkk
nm_nx   INC     nb_k
        LDA     nb_k
        CMPA    #15
        BNE     nm_k
        LDB     nb_i
        LDX     #nb_bk
        LDA     nb_bkk
        INCA
        STA     B,X
        LDD     nb_best
        TSTA
        BEQ     nm_d
        LDB     #255
nm_d    LDX     #nb_bd
        LDA     nb_i
        EXG     A,B
        STA     B,X                     ; (A = the distance, B = the index)
        INC     nb_i
        BRA     nm_lp
nm_end
; -- the user slot: most notes x worst fit
        CLR     nb_user
        LDD     #0
        STD     nb_bkey
        CLR     nb_i
nu_lp   LDA     nb_i
        CMPA    nb_n
        BHS     nu_dn
        LDB     nb_i
        LDX     #nb_pch
        LDA     B,X
        CMPA    #16
        BHS     nu_nx
        LDX     #nb_cnt
        LDA     A,X
        PSHS    A
        LDB     nb_i
        LDX     #nb_bd
        LDA     B,X
        PULS    B
        MUL
        CMPD    nb_bkey
        BLS     nu_nx
        STD     nb_bkey
        LDA     nb_i
        INCA
        STA     nb_user
nu_nx   INC     nb_i
        BRA     nu_lp
nu_dn
; -- the header, over the patches
        LDA     nb_ablk
        STA     ad_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        LBSR    nb_where
        LBSR    nb_mkhdr
nh_nd   LDA     nb_ablk                 ; converted: marked (in the block's own window)
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        LDX     nb_ax
        LDA     #$81
        STA     6,X
        BRA     nb_go
nb_pos  LBSR    nb_where
        ENDC
nb_go   LBSR    map_out
        LDA     nb_hblk
        LDX     nb_hx
        PSHS    A
        TFR     X,D
        SUBD    #WIN
        TFR     D,X
        PULS    A
        LBSR    adlib_begin
        LDA     #1
        PULS    Y,U,PC
nb_fail LBSR    map_out
        CLRA
        PULS    Y,U,PC

; nb_mkhdr: X -> where the 48-byte header goes: written (adlibsound.convert's)
nb_mkhdr
        IFDEF   GAME_LOOM
        LDB     nb_ticks                ; Loom: the speed is doubled
        CLRA
        ASLB
        ROLA
        ELSE
        LDB     nb_ticks
        CLRA
        ENDC
        LBSR    stepf
        STD     ,X
        LDA     #2                      ; native, +1 loops
        TST     nb_once
        BNE     nh_nl
        LDA     #3
nh_nl   STA     2,X
        LDA     #SHIFT
        STA     3,X
        LDA     #40
        STA     4,X
        CLR     5,X
        CLR     6,X
        CLR     7,X
        TST     nb_once
        BNE     nh_nlp
        LDD     nb_lp
        STD     5,X
nh_nlp
        IFNDEF  OPL_DRV
        LDA     nb_user
        BEQ     nh_nu
        DECA
        LDB     #16
        MUL
        LDY     #nb_pt
        LEAY    D,Y
        LBSR    nb_opll
        LDY     #nb_o
        LEAU    8,X
        LDB     #8
nh_cu   LDA     ,Y+
        STA     ,U+
        DECB
        BNE     nh_cu
        BRA     nh_ch
        ENDC
nh_nu   LEAU    8,X
        LDB     #8
nh_zu   CLR     ,U+
        DECB
        BNE     nh_zu
nh_ch   LEAU    16,X                    ; every channel the piano, no drum
        LDB     #16
        IFDEF   OPL_DRV
        CLRA                            ; (instrument 0)
        ELSE
        LDA     #$30
        ENDC
nh_pi   STA     ,U+
        DECB
        BNE     nh_pi
        LDB     #16
nh_dz   CLR     ,U+
        DECB
        BNE     nh_dz
        CLR     nb_i
        CLR     nb_dr
nh_lp   LDA     nb_i
        CMPA    nb_n
        LBHS    nh_end
        LDB     nb_i
        LDY     #nb_pch
        LDA     B,Y
        CMPA    #16
        LBHS    nh_nx
        STA     nb_ch
        LBSR    nb_pp
        LDA     9,Y                     ; its volume: the carrier's level >> 2
        ANDA    #63
        LSRA
        LSRA
        STA     nb_v
        IFDEF   OPL_DRV
        LDA     nb_i                    ; (its own patch)
        ELSE
        LDB     nb_i
        LDU     #nb_bk
        LDA     B,U
        INCB
        CMPB    nb_user
        BNE     nh_k
        CLRA                            ; (the user slot)
nh_k
        ENDC
        ASLA
        ASLA
        ASLA
        ASLA
        ORA     nb_v
        LEAU    16,X
        LDB     nb_ch
        STA     B,U
        LDA     13,Y                    ; a drum: its bit
        BEQ     nh_nx
        CMPA    #5
        BHI     nh_nx
        LDU     #drumtab
        LDA     A,U
        STA     nb_dr
        LEAU    32,X
        LDB     nb_ch
        STA     B,U
nh_nx   INC     nb_i
        LBRA    nh_lp
nh_end  TST     nb_dr
        BEQ     nh_rt
        LDA     2,X
        ORA     #4
        STA     2,X
nh_rt   RTS

; nb_where: the window on the block, X (and nb_hx) at the header (+103)
nb_where
        LDA     nb_ablk
        STA     ad_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        LDX     nb_ax
        LEAX    103,X
        LBSR    norm
        STX     nb_hx
        LDA     ad_blk
        STA     nb_hblk
        RTS

; nb_pp: Y -> the patch nb_i
nb_pp   LDA     nb_i
        LDB     #16
        MUL
        LDY     #nb_pt
        LEAY    D,Y
        RTS

; nb_tempo: X -> a tempo event's data: its step (16.8, as the track's other
; one) goes in, with a 0 after; X kept
nb_tempo
        PSHS    X
        LDD     ,X                      ; (the first two bytes: 0x73000 / this)
        BNE     nt_nz
        LDD     #1
nt_nz   CMPD    #31
        BHS     nt_div
        LDD     #$FFFF                  ; (a speed past the step's range)
        BRA     nt_st
nt_div  LBSR    nb_div
        LBSR    stepf
nt_st   LDX     ,S
        STD     ,X
        CLR     2,X
        PULS    X,PC

; nb_div: D = $73000 / D (D >= 31)
nb_div  STD     nb_dv
        LDD     #0
        STD     nb_r
        STD     nb_q
        LDA     #$07
        STA     nb_d2
        LDA     #$30
        STA     nb_d1
        CLR     nb_d0
        LDA     #24
        STA     nb_cn
dv_lp   ASL     nb_d0
        ROL     nb_d1
        ROL     nb_d2
        ROL     nb_r+1
        ROL     nb_r
        BCS     dv_sub
        LDD     nb_r
        CMPD    nb_dv
        BLO     dv_no
dv_sub  LDD     nb_r
        SUBD    nb_dv
        STD     nb_r
        ORCC    #1
        BRA     dv_q
dv_no   ANDCC   #$FE
dv_q    ROL     nb_q+1
        ROL     nb_q
        DEC     nb_cn
        BNE     dv_lp
        LDD     nb_q
        RTS

; stepf: D = a speed (Loom's doubled) -> the track's step per frame (x256):
; Loom 4.2578 x (4 + 1/4 + 1/128), Indy 3 7.8672 x (8 - 1/8 - 1/128)
; (adlibsound.py: 256 x 472 x speed / (473 or 256) / 60), at most $FFFF
stepf   STD     nb_s
        IFDEF   GAME_LOOM
        ASLB
        ROLA
        ASLB
        ROLA
        STD     nb_t
        LDD     nb_s
        LSRA
        RORB
        LSRA
        RORB
        ADDD    nb_t
        STD     nb_t
        LDD     nb_s
        ASLB
        ROLA
        TFR     A,B
        CLRA
        ADDD    nb_t
        RTS
        ELSE
        CMPD    #8192
        BLO     sf_ok
        LDD     #$FFFF
        RTS
sf_ok   ASLB
        ROLA
        ASLB
        ROLA
        ASLB
        ROLA
        STD     nb_t
        LDD     nb_s
        LSRA
        RORB
        LSRA
        RORB
        LSRA
        RORB
        STD     nb_u
        LDD     nb_t
        SUBD    nb_u
        STD     nb_t
        LDD     nb_s
        ASLB
        ROLA
        TFR     A,B
        CLRA
        STD     nb_u
        LDD     nb_t
        SUBD    nb_u
        RTS
        ENDC

        IFNDEF  OPL_DRV
; nb_opll: Y -> a patch: nb_o = its nearest YM2413 user instrument
nb_opll LDA     3,Y
        STA     nb_o
        LDA     8,Y
        STA     nb_o+1
        LDA     4,Y
        STA     nb_o+2
        LDA     5,Y
        STA     nb_o+4
        LDA     10,Y
        STA     nb_o+5
        LDA     6,Y
        STA     nb_o+6
        LDA     11,Y
        STA     nb_o+7
        LDA     9,Y
        ANDA    #$C0
        LDB     12,Y
        ANDB    #3
        BEQ     no_w1
        ORA     #$10
no_w1   LDB     7,Y
        ANDB    #3
        BEQ     no_w2
        ORA     #$08
no_w2   LDB     2,Y
        LSRB
        ANDB    #7
        PSHS    B
        ORA     ,S+
        STA     nb_o+3
        RTS

; absd: B = |A - B|
absd    PSHS    B
        SUBA    ,S+
        BCC     ab_p
        NEGA
ab_p    TFR     A,B
        RTS

; nb_dist: D = how far the YM2413 instrument at X is from the one at Y
; (adlibsound.distance)
nb_dist PSHS    X,Y
        LDD     #0
        STD     nb_dd
        LDA     #2
        STA     nb_ct
dd_k    LDA     ,X
        ANDA    #15
        LDB     ,Y
        ANDB    #15
        LBSR    absd
        LDA     #3
        MUL
        ADDD    nb_dd
        STD     nb_dd
        LDA     ,X
        EORA    ,Y
        ANDA    #$20
        BEQ     dd_n
        LDD     nb_dd
        ADDD    #4
        STD     nb_dd
dd_n    LEAX    1,X
        LEAY    1,Y
        DEC     nb_ct
        BNE     dd_k
        LDA     ,X                      ; modulation depth / 2
        ANDA    #63
        LDB     ,Y
        ANDB    #63
        LBSR    absd
        LSRB
        CLRA
        ADDD    nb_dd
        STD     nb_dd
        LDA     1,X                     ; feedback x 2
        ANDA    #7
        LDB     1,Y
        ANDB    #7
        LBSR    absd
        ASLB
        CLRA
        ADDD    nb_dd
        STD     nb_dd
        LEAX    2,X
        LEAY    2,Y
        LDA     #4
        STA     nb_ct
dd_r    LDA     ,X
        LSRA
        LSRA
        LSRA
        LSRA
        LDB     ,Y
        LSRB
        LSRB
        LSRB
        LSRB
        LBSR    absd
        ASLB
        CLRA
        ADDD    nb_dd
        STD     nb_dd
        LDA     ,X
        ANDA    #15
        LDB     ,Y
        ANDB    #15
        LBSR    absd
        CLRA
        ADDD    nb_dd
        STD     nb_dd
        LEAX    1,X
        LEAY    1,Y
        DEC     nb_ct
        BNE     dd_r
        LDD     nb_dd
        PULS    X,Y,PC

        ENDC
drumtab         FCB     $00,$10,$08,$04,$02,$01
        IFNDEF  OPL_DRV
; the YM2413's instruments 1-15 (emu2413's dump, as adlibsound.OPLL_ROM)
opll_rom        FCB     $71,$61,$1E,$17,$D0,$78,$00,$17
                FCB     $13,$41,$1A,$0D,$D8,$F7,$23,$13
                FCB     $13,$01,$99,$00,$F2,$C4,$21,$23
                FCB     $11,$61,$0E,$07,$8D,$64,$70,$27
                FCB     $32,$21,$1E,$06,$E1,$76,$01,$28
                FCB     $31,$22,$16,$05,$E0,$71,$00,$18
                FCB     $21,$61,$1D,$07,$82,$81,$11,$07
                FCB     $33,$21,$2D,$13,$B0,$70,$00,$07
                FCB     $61,$61,$1B,$06,$64,$65,$10,$17
                FCB     $41,$61,$0B,$18,$85,$F0,$81,$07
                FCB     $33,$01,$83,$11,$EA,$EF,$10,$04
                FCB     $17,$C1,$24,$07,$F8,$F8,$22,$12
                FCB     $61,$50,$0C,$05,$D2,$F5,$40,$42
                FCB     $01,$01,$55,$03,$E9,$90,$03,$02
                FCB     $41,$41,$89,$03,$F1,$E4,$C0,$13

        ENDC

nb_dry          RMB     1
nb_ablk         RMB     1
nb_ax           RMB     2
nb_hx           RMB     2
nb_hblk         RMB     1
nb_ticks        RMB     1
nb_once         RMB     1
nb_lp           RMB     2
nb_n            RMB     1
nb_i            RMB     1
nb_k            RMB     1
nb_bkk          RMB     1
nb_ch           RMB     1
nb_v            RMB     1
nb_dr           RMB     1
nb_user         RMB     1
nb_run          RMB     1
nb_ev           RMB     2
nb_best         RMB     2
nb_bkey         RMB     2
nb_dd           RMB     2
nb_ct           RMB     1
nb_s            RMB     2
nb_t            RMB     2
nb_u            RMB     2
nb_dv           RMB     2
nb_r            RMB     2
nb_q            RMB     2
nb_d0           RMB     1
nb_d1           RMB     1
nb_d2           RMB     1
nb_cn           RMB     1
nb_o            RMB     8
nb_pch          RMB     8
nb_bk           RMB     8
nb_bd           RMB     8
nb_cnt          RMB     16
nb_pt           RMB     128
        IFDEF   OPL_DRV
nb_hdr          RMB     48
op_o            RMB     1
op_m            RMB     1
op_v            RMB     1
op_c            RMB     1
op_b            RMB     1
        ENDC
        ENDC

; ---- state ---------------------------------------------------------------------
sv5             RMB     1
sv6             RMB     1
ad_blk          RMB     1
ad_bblk         RMB     1               ; the track's start (a loop)
ad_base         RMB     2
ad_x            RMB     2
ad_step         RMB     2
ad_rem          RMB     3               ; ticks to the next event, 16.8 signed
ad_done         RMB     1
ad_run          RMB     1
ad_steal        RMB     1
        IFDEF   SFX_OVL
ad_user         RMB     8
        ENDC
ad_chan         RMB     16
ad_drum         RMB     16              ; (straight after ad_chan)
vc_ch           RMB     NVOICE          ; per YM2413 channel: MIDI channel, $FF free
vc_note         RMB     NVOICE
        IFDEF   OPL_DRV
vc_ins          RMB     NVOICE
        ENDC
t_ch            RMB     1
t_note          RMB     1
t_vol           RMB     1
t_sh            RMB     1
t_hit           RMB     1
ad_nv           RMB     2               ; melodic channels: 9, or 6 with drums
ad_rhy          RMB     1               ; the drums keyed (register $0E's bits)
ad_flags        RMB     1
ad_shift        RMB     1
ad_loop         RMB     2
ad_llead        RMB     1
vq              RMB     2

        ENDSECTION
