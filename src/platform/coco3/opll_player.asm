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
        IFDEF   DRV_OVERLAY
        INCLUDE "syms.inc"              ; (the engine's, from its map: an overlay)
fm_write        EQU     fm_write_AT
        ELSE
fm_write        IMPORT
        ENDC
adlib_notes     IMPORT

; ---- mapping ------------------------------------------------------------------
map_in  LDA     MMU_SLOT5
        ANDA    #$3F
        STA     sv5
        LDA     MMU_SLOT6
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
ab_v    TFR     Y,D                     ; every channel keyed off, silent
        TFR     B,A
        ADDA    #$20
        CLRB
        JSR     fm_write
        TFR     Y,D
        TFR     B,A
        ADDA    #$30
        LDB     #$0F
        JSR     fm_write
        LDA     #$FF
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
        CLR     ad_run
        CLR     ad_done
        LBSR    map_out
        PULS    Y,U,PC

; ---- adlib_tick: one frame; Z set when the music is over ---------------------
adlib_tick
        PSHS    Y,U
        LDA     ad_done
        BNE     at_over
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
        LDD     #$0E20
        JSR     fm_write
at_nd   INC     ad_done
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
        LDA     #$0E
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
no_f2   LDA     vc_ch,Y
        CMPA    #$FF
        BEQ     no_got
        LEAY    1,Y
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
no_got  LDA     vc_ch,Y
        CMPA    #$FF
        BEQ     no_fr
        TFR     Y,D                     ; busy: key off first (restrike)
        TFR     B,A
        ADDA    #$20
        CLRB
        JSR     fm_write
no_fr   LDX     #ad_chan                ; instrument and volume
        LDB     t_ch
        LDB     B,X
        ORB     t_vol
        PSHS    B
        TFR     Y,D
        TFR     B,A
        ADDA    #$30
        PULS    B
        JSR     fm_write
        LBSR    pitch                   ; F-number, block
        CLRA
        LSLB
        ROLA
        LDX     #adlib_notes
        LEAX    D,X
        TFR     Y,D
        TFR     B,A
        ADDA    #$10
        LDB     1,X
        JSR     fm_write
        TFR     Y,D
        TFR     B,A
        ADDA    #$20
        LDB     ,X
        ORB     #$10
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
        LDA     #$0E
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
        ADDA    #$20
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
as_lp   TFR     Y,D
        TFR     B,A
        ADDA    #$20
        CLRB
        JSR     fm_write
        LDA     #$FF
        STA     vc_ch,Y
        LEAY    1,Y
        CMPY    #NVOICE
        BNE     as_lp
        LDA     #1
        STA     ad_done
        PULS    Y,PC

; rhythm mode: the drums' pitches and volumes, then the mode on
rsetup          FCB     $16,$20,$17,$50,$18,$C0,$26,$05,$27,$05
                FCB     $28,$01,$36,$02,$37,$22,$38,$22,$0E,$20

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
ad_chan         RMB     16
ad_drum         RMB     16              ; (straight after ad_chan)
vc_ch           RMB     NVOICE          ; per YM2413 channel: MIDI channel, $FF free
vc_note         RMB     NVOICE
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
