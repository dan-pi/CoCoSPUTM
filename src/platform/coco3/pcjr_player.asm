; SPUTM-CoCo - the DOS version's PCjr/Tandy 3-voice music, played as it is
; and turned into AY-3-8913 writes as it plays
;
; The enhanced DOS Maniac Mansion has its music as note scripts for the
; PCjr / Tandy 1000 sound chip (SN76489: three square-wave tones and a
; noise voice). This is that game's player (as ScummVM has it:
; Player_V2Base, PCjr mode), run on the 6809 from the resource itself, the
; DOS file's bytes unchanged (gamesound.py stores it as the music entry's
; PCjr version). Each 60 Hz tick steps the player as often as the PC's
; 236 Hz timer would have (236/60 by an accumulator), then sets the
; Speech/Sound Cartridge's AY from the chip's state, writing only the
; registers that changed (through the cartridge queue, q_pair):
;
;   tones A-C   the SN76489's 10-bit dividers as they are (the AY there
;               runs at half the PCjr's clock and divides by 16, not 32:
;               the same pitch)
;   volumes     the chip's 4-bit attenuation (2 dB a step) mapped to AY
;               levels (about 3 dB a step)
;   noise       period 16 / 31 / 31 for the chip's three fixed rates, or
;               voice 3's divider (capped at 31); on a free AY channel, or
;               mixed into the quietest
;
; The resource is reached through slots 5 and 6 ($A000-$DFFF: its block
; and the next, so it may straddle a block end), borrowed for the tick and
; put back, as the rest of the sound code does.
;
; Calls (sound_asm.asm, IRQ masked): pcjr_begin (A = first block, X =
; offset in it: the resource), pcjr_tick (Z set when the music has ended).
; tools/coco3/pcjrsound.py is the same player in Python (the reference).
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

MMU_SLOT5       EQU     $FFA5
MMU_SLOT6       EQU     $FFA6
WIN             EQU     $A000
HDR             EQU     4               ; size u16 + 2: priority, restartable
PLAYER_HZ       EQU     236
TICK_HZ         EQU     60

; a channel: 25 words, big-endian, at these offsets (the original's)
C_TIME          EQU     0
C_NEXT          EQU     2
C_BASEF         EQU     4
C_FDELTA        EQU     6
C_FREQ          EQU     8
C_VOL           EQU     10
C_VDELTA        EQU     12
C_TEMPO         EQU     14
C_PAUSE         EQU     16
C_TRANSP        EQU     18
C_NLEN          EQU     20
C_HCURVE        EQU     22
C_HOFF          EQU     24
C_HCOUNT        EQU     26
C_FMTAB         EQU     28
C_FMOFF         EQU     30
C_FMINCR        EQU     32
C_FMMUL         EQU     34
C_FMMOD         EQU     36
CSIZE           EQU     50

        PRAGMA  autobranchlength
        SECTION code

pcjr_begin      EXPORT
pcjr_tick       EXPORT
q_pair          IMPORT
pj_note_lengths IMPORT
pj_hull_offsets IMPORT
pj_hulls        IMPORT
pj_fm_lengths   IMPORT
pj_fm_offsets   IMPORT
pj_fm_table     IMPORT
pj_freqs        IMPORT

; ---- mapping ------------------------------------------------------------------
map_in  LDA     MMU_SLOT5
        ANDA    #$3F
        STA     sv5
        LDA     MMU_SLOT6
        ANDA    #$3F
        STA     sv6
        LDA     pj_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        RTS

map_out LDA     sv5
        STA     MMU_SLOT5
        LDA     sv6
        STA     MMU_SLOT6
        RTS

; ---- pcjr_begin: A = block, X = offset of the resource ----------------------
pcjr_begin
        PSHS    Y,U
        STA     pj_blk
        TFR     X,D
        ANDA    #$1F
        ADDD    #WIN
        STD     pj_base
        LDX     #shadow                 ; every AY register written afresh
        LDB     #14
pb_sh   CLR     ,X
        COM     ,X+                     ; ($FF: not a value written)
        DECB
        BNE     pb_sh
        CLR     acc
        BSR     map_in
        LDD     pj_base
        LBSR    chain
        LBSR    map_out
        PULS    Y,U,PC

; chain: D = the resource (mapped): channels from its PCjr offsets
chain   STD     cur
        LDX     #chans
        LDB     #4*CSIZE
ch_clr  CLR     ,X+
        DECB
        BNE     ch_clr
        LDX     cur
        LEAX    HDR+10,X                ; the four channels' first commands
        LDU     #chans
        LDB     #4
ch_lp   PSHS    B
        LDB     ,X+                     ; (little-endian)
        LDA     ,X+
        STD     C_NEXT,U
        BEQ     ch_nx
        LDD     #1
        STD     C_TIME,U
ch_nx   LEAU    CSIZE,U
        PULS    B
        DECB
        BNE     ch_lp
        RTS

; ---- pcjr_tick: one 60 Hz tick; Z set if the music is over ----------------
pcjr_tick
        PSHS    Y,U
        LDD     cur
        BEQ     pt_over
        BSR     map_in
        LDB     acc
pt_acc  ADDB    #PLAYER_HZ-TICK_HZ*3    ; (236 = 3 x 60 + 56: three ticks, and
        CMPB    #TICK_HZ                ;  a fourth when the remainder's up)
        BLO     pt_3
        SUBB    #TICK_HZ
        STB     acc
        LBSR    step
        BRA     pt_rest
pt_3    STB     acc
pt_rest LBSR    step
        LBSR    step
        LBSR    step
        LBSR    map_out
        LBSR    output
        LDD     cur                     ; (Z: over)
        PULS    Y,U,PC
pt_over LBSR    silence
        CLRA                            ; Z
        PULS    Y,U,PC

; step: one player tick (nextTick)
step    LDD     cur
        BEQ     st_out
        LDU     #chans
        LDB     #4
st_lp   PSHS    B
        LDD     C_TIME,U
        BEQ     st_nx
        PSHS    U
        BSR     next_freqs
        PULS    U
st_nx   LEAU    CSIZE,U
        PULS    B
        DECB
        BNE     st_lp
st_out  RTS

; next_freqs: U = channel
next_freqs
        LDD     C_VOL,U
        ADDD    C_VDELTA,U
        STD     C_VOL,U
        LDD     C_BASEF,U
        ADDD    C_FDELTA,U
        STD     C_BASEF,U
        LDD     C_FMMOD,U               ; freqmod_offset = (offset + incr) mod modulo
        BEQ     nf_fm0
        STD     tmp
        LDD     C_FMOFF,U
        ADDD    C_FMINCR,U
        BCS     nf_big                  ; (past 65535: once round)
nf_mod  CMPD    tmp
        BLO     nf_fmok
nf_sub  SUBD    tmp
        BRA     nf_mod
nf_big  SUBD    tmp                     ; (17 bits: take the modulo off first)
        BRA     nf_mod
nf_fm0  CLRA
        CLRB
nf_fmok STD     C_FMOFF,U
        ; freq = table[fmtab + offset/16] * multiplier / 256 + base_freq
        LSRA
        RORB
        LSRA
        RORB
        LSRA
        RORB
        LSRA
        RORB
        ADDD    C_FMTAB,U
        ADDD    #pj_fm_table
        TFR     D,X
        LDA     ,X                      ; signed
        STA     sgn
        BPL     nf_pos
        NEGA
nf_pos  STA     tmp                     ; |t|
        LDB     C_FMMUL+1,U
        MUL                             ; |t| * mult lo
        STA     tmp+1                   ; (>> 8: its high byte)
        LDA     tmp
        LDB     C_FMMUL,U
        MUL                             ; |t| * mult hi: whole
        ADDB    tmp+1
        ADCA    #0                      ; D = |t| * mult / 256
        TST     sgn
        BPL     nf_add
        COMA                            ; (towards zero, as C's /)
        COMB
        ADDD    #1
nf_add  ADDD    C_BASEF,U
        STD     C_FREQ,U
        LDD     C_NLEN,U                ; note over: the hull's release
        BEQ     nf_time
        SUBD    #1
        STD     C_NLEN,U
        BNE     nf_time
        LDD     #16
        STD     C_HOFF,U
        LDD     #1
        STD     C_HCOUNT,U
nf_time LDD     C_TIME,U
        SUBD    #1
        STD     C_TIME,U
        BNE     nf_hull
        PSHS    U
        LBSR    execute
        PULS    U
nf_hull LDD     C_HCOUNT,U
        BEQ     nf_out
        SUBD    #1
        STD     C_HCOUNT,U
        BNE     nf_out
nf_hlp  LDD     C_HOFF,U                ; hulls[hull_curve + hull_offset / 2]
        LSRA
        RORB
        ADDD    C_HCURVE,U
        LSLB
        ROLA
        ADDD    #pj_hulls
        TFR     D,X
        LDD     2,X
        CMPD    #$FFFF
        BNE     nf_hset
        LDD     ,X                      ; a level
        STD     C_VOL,U
        BNE     nf_hnx
        STD     C_VDELTA,U
nf_hnx  LDD     C_HOFF,U
        ADDD    #4
        STD     C_HOFF,U
        BRA     nf_hlp
nf_hset STD     C_HCOUNT,U              ; a slope, for so many ticks
        LDD     ,X
        STD     C_VDELTA,U
        LDD     C_HOFF,U
        ADDD    #4
        STD     C_HOFF,U
nf_out  RTS

; ---- execute: U = the channel whose time is up --------------------------
; X runs through the script; chan (U) may be redirected by $FD.
execute STU     ex_cur
        LDD     C_NEXT,U
        LBEQ    check_stopped
        ADDD    cur
        TFR     D,X
ex_lp   LDA     ,X+
        CMPA    #$F8
        LBLO    ex_notes
        CMPA    #$F8
        BNE     ex_f9
        LDB     ,X+                     ; hull curve
        ANDB    #$FE
        LDY     #pj_hull_offsets
        LDD     B,Y
        STD     C_HCURVE,U
        BRA     ex_lp
ex_f9   CMPA    #$F9
        BNE     ex_fa
        LDB     ,X+                     ; freqmod curve
        LSRB
        LSRB
        LSLB
        STB     tmp2
        LDY     #pj_fm_offsets
        LDD     B,Y
        STD     C_FMTAB,U
        LDB     tmp2
        LDY     #pj_fm_lengths
        LDD     B,Y
        STD     C_FMMOD,U
        BRA     ex_lp
ex_fa   CMPA    #$FA
        BEQ     ex_clear
        CMPA    #$FD
        BNE     ex_fb
        LDB     ,X+                     ; another channel: offset / 50
        LDA     ,X+
        CLR     tmp
ex_div  CMPD    #CSIZE
        BLO     ex_dv
        SUBD    #CSIZE
        INC     tmp
        BRA     ex_div
ex_dv   LDB     tmp
        CMPB    #5
        BLO     ex_dok
        LDB     #4
ex_dok  LDA     #CSIZE
        MUL
        ADDD    #chans
        TFR     D,U
ex_clear
        LDD     #0
        STD     C_NEXT,U
        STD     C_BASEF,U
        STD     C_FDELTA,U
        STD     C_FREQ,U
        STD     C_VOL,U
        STD     C_VDELTA,U
        STD     C_PAUSE,U
        STD     C_TRANSP,U
        STD     C_HCURVE,U
        STD     C_HOFF,U
        STD     C_HCOUNT,U
        STD     C_FMTAB,U
        STD     C_FMOFF,U
        STD     C_FMINCR,U
        STD     C_FMMUL,U
        STD     C_FMMOD,U
        BRA     ex_lp
ex_fb   CMPA    #$FB
        BNE     ex_fc
        LDX     retaddr                 ; return from a subroutine
        BRA     ex_lp
ex_fc   CMPA    #$FC
        BNE     ex_fe
        LDB     ,X+                     ; call a subroutine
        LDA     ,X+
        STX     retaddr
        ADDD    cur
        TFR     D,X
        LBRA    ex_lp
ex_fe   CMPA    #$FE
        BNE     ex_ff
        LDB     ,X+                     ; loop: counter word k/2, offset
        LEAY    B,U
        LDB     ,X+
        LDA     ,X+
        STD     tmp
        LDD     ,Y
        BEQ     ex_jump                 ; (0: jump, no count)
        SUBD    #1
        STD     ,Y
        LBEQ    ex_lp
ex_jump TFR     X,D
        ADDD    tmp
        TFR     D,X
        LBRA    ex_lp
ex_ff   CMPA    #$FF
        LBNE    ex_lp                   ; ($F8-$FF others: nothing)
        LDB     ,X+                     ; set word k/2
        PSHS    B
        LEAY    B,U
        LDB     ,X+
        LDA     ,X+
        STD     ,Y
        PULS    B
        TSTB
        LBNE    ex_lp
        LBRA    ex_end                  ; (word 0: the wait, done)

; notes: A = the opcode
ex_notes
        STA     op
        TFR     A,B                     ; dest = channels[(op >> 5) & 3]
        LSRB
        LSRB
        LSRB
        LSRB
        LSRB
        ANDB    #3
        LDA     #CSIZE
        MUL
        ADDD    #chans
        STD     dest
        LDA     op
        BMI     ex_long
        LDD     C_TEMPO,U               ; time = tempo (or 1) * note_lengths[op & $1F]
        BNE     ex_tok
        LDB     #1
ex_tok  STD     tmp
        LDB     op
        ANDB    #$1F
        LDY     #pj_note_lengths
        LDB     B,Y
        STB     tmp2
        LDA     tmp+1
        MUL
        STD     C_TIME,U
        LDA     tmp
        LDB     tmp2
        MUL
        TFR     B,A
        CLRB
        ADDD    C_TIME,U
        STD     C_TIME,U
        LDA     ,X+                     ; the note
        TFR     A,B
        ANDB    #$80
        STB     last
        ANDA    #$7F
        CMPA    #$7F
        LBEQ    ex_end                  ; a rest
        BRA     ex_note
ex_long LDA     op                      ; time = (op & 7) << 8 | next byte
        ANDA    #7
        LDB     ,X+
        STD     C_TIME,U
        LDA     op
        BITA    #$10
        LBNE    ex_end                  ; a rest
        CLR     last
        LDA     ,X+
        ANDA    #$7F
ex_note TFR     A,B                     ; D = note + dest's transpose
        CLRA
        LDY     dest
        ADDD    C_TRANSP,Y
ex_neg  TSTA
        BPL     ex_npos
        ADDD    #12
        BRA     ex_neg
ex_npos CLR     octave                  ; octave = note / 12, note = note % 12
ex_oct  CMPD    #12
        BLO     ex_odone
        SUBD    #12
        INC     octave
        BRA     ex_oct
ex_odone
        STB     note
        LDD     C_TIME,U                ; dest gets the length
        STD     C_TIME,Y
        SUBD    C_PAUSE,Y
        STD     C_NLEN,Y
        LDD     #0
        STD     C_HOFF,Y
        LDD     #1
        STD     C_HCOUNT,Y
        CMPY    #chans+3*CSIZE
        BNE     ex_tone
        LDA     note                    ; the noise voice: hull 196 + note * 12,
        LDB     #12                     ;  "frequency" 384 - 64 * octave
        MUL
        ADDD    #196
        STD     C_HCURVE,Y
        LDA     octave
        LDB     #64
        MUL
        PSHS    D
        LDD     #384
        SUBD    ,S++
        BRA     ex_fset
ex_tone LDB     note                    ; freqs[note] >> octave
        LSLB
        PSHS    Y
        LDY     #pj_freqs
        LDD     B,Y
        PULS    Y
        PSHS    B
        LDB     octave
        STB     tmp2
        PULS    B
ex_sh   TST     tmp2
        BEQ     ex_fset
        LSRA
        RORB
        DEC     tmp2
        BRA     ex_sh
ex_fset STD     C_FREQ,Y
        STD     C_BASEF,Y
        TST     last
        BNE     ex_end
        LDA     ,X+                     ; the next note of the chord
        STA     op
        LBRA    ex_notes

ex_end  LDU     ex_cur                  ; the channel run, again
        LDD     C_TIME,U
        BEQ     ex_stop
        TFR     X,D
        SUBD    cur
        STD     C_NEXT,U
        RTS
ex_stop LDD     #0
        STD     C_NEXT,U
check_stopped
        LDX     #chans
        LDB     #4
cs_lp   LDY     ,X
        BNE     cs_out                  ; a channel still has time
        LEAX    CSIZE,X
        DECB
        BNE     cs_lp
        LDD     #0                      ; all done: the music is over
        STD     cur
cs_out  RTS

; ---- output: the chip's state -> the AY ------------------------------------
; voice i: divider = freq >> 6, attenuation (~volume) >> 12 while it sounds
output  LDU     #chans
        LDY     #regs
        CLRB
ou_lp   PSHS    B
        LDD     C_FREQ,U
        BSR     shr6
        CMPD    #1023
        BLS     ou_dok
        LDD     #1023
ou_dok  STB     ,Y+                     ; tone period lo, hi
        STA     ,Y+
        STD     tmp
        BSR     att_of                  ; A = level
        LDX     tmp
        BNE     ou_von
        CLRA                            ; (divider 0: silent)
ou_von  PULS    B
        LDX     #vol
        STA     B,X
        LEAU    CSIZE,U
        INCB
        CMPB    #3
        BLO     ou_lp
        BSR     att_of                  ; the noise voice (U = channel 3)
        STA     nvol
        BNE     ou_nz
        CLRA                            ; (silent: period 0)
        BRA     ou_np1
ou_nz   LDD     C_FREQ,U
        BSR     shr6
        ANDB    #3
        CMPB    #3
        BEQ     ou_n3
        LDA     #16                     ; its rates: 16, 31, 31
        TSTB
        BEQ     ou_np
        LDA     #31
        BRA     ou_np
ou_n3   LDD     regs+4                  ; voice 3's divider (lo, hi), capped
        TSTB
        BNE     ou_n31
        CMPA    #31
        BLS     ou_np
ou_n31  LDA     #31
ou_np   TSTA
        BNE     ou_np1
        INCA
ou_np1  STA     regs+6
        LDX     #vol
        LDB     #$3F                    ; mixer: all off, then the tones sounding
        TST     ,X
        BEQ     ou_m1
        ANDB    #$FE
ou_m1   TST     1,X
        BEQ     ou_m2
        ANDB    #$FD
ou_m2   TST     2,X
        BEQ     ou_m3
        ANDB    #$FB
ou_m3   STB     regs+7
        LDB     nvol
        BEQ     ou_vols
        LDA     #2                      ; noise: on a free channel (C first)
ou_free TST     A,X
        BEQ     ou_got
        DECA
        BPL     ou_free
        CLRA                            ; none free: the quietest
        LDB     1,X
        CMPB    ,X
        BHS     ou_q1
        LDA     #1
ou_q1   LDB     2,X
        CMPB    A,X
        BHS     ou_got
        LDA     #2
ou_got  LDB     A,X                     ; its level: the louder of the two
        CMPB    nvol
        BHS     ou_nb
        LDB     nvol
        STB     A,X
ou_nb   LDX     #noise_bit
        LDB     A,X
        COMB
        ANDB    regs+7
        STB     regs+7
ou_vols LDX     #vol
        LDA     ,X
        STA     regs+8
        LDA     1,X
        STA     regs+9
        LDA     2,X
        STA     regs+10
        LDX     #regs                   ; write what changed
        LDY     #shadow
        CLRA
ou_w    LDB     A,X
        CMPB    A,Y
        BEQ     ou_wn
        STB     A,Y
        PSHS    A,X,Y
        PSHS    CC
        ORCC    #$50
        LBSR    q_pair
        PULS    CC
        PULS    A,X,Y
ou_wn   INCA
        CMPA    #11
        BLO     ou_w
        RTS

noise_bit
        FCB     $08,$10,$20

; shr6: D >>= 6
shr6    LSRA
        RORB
        LSRA
        RORB
        LSRA
        RORB
        LSRA
        RORB
        LSRA
        RORB
        LSRA
        RORB
        RTS

; att_of: U = channel -> A = AY level (0 when silent)
att_of  LDD     C_TIME,U
        BEQ     ao_off
        LDD     C_VOL,U
        BEQ     ao_off
        COMA                            ; (65535 - volume) >> 12
        LSRA
        LSRA
        LSRA
        LSRA
        LDX     #ay_levels
        LDA     A,X
        RTS
ao_off  CLRA
        RTS

; silence: all three AY volumes 0
silence LDD     #$0800
        BSR     sl_q
        LDD     #$0900
        BSR     sl_q
        LDD     #$0A00
sl_q    PSHS    CC
        ORCC    #$50
        LBSR    q_pair
        PULS    CC,PC

; SN76489 attenuation 0-15 (2 dB a step; 15 off) -> AY level (about 3 dB)
ay_levels
        FCB     15,14,14,13,12,12,11,10,10,9,8,8,7,6,6,0

; ---- state ---------------------------------------------------------------
chans           RMB     5*CSIZE         ; (a 5th: what $FD clears out of range)
cur             RMB     2               ; the resource playing (mapped), 0 none
pj_base         RMB     2
pj_blk          RMB     1
retaddr         RMB     2
acc             RMB     1
ex_cur          RMB     2
dest            RMB     2
op              RMB     1
last            RMB     1
note            RMB     1
octave          RMB     1
tmp             RMB     2
tmp2            RMB     1
sgn             RMB     1
sv5             RMB     1
sv6             RMB     1
regs            RMB     14
shadow          RMB     14
vol             RMB     3
nvol            RMB     1

        ENDSECTION
