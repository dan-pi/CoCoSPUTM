; CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; the DOS version's PCjr/Tandy 3-voice music, played as it is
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


        IFDEF   COCO2_DIRECT
; The demo loads one short sound resource at $5000. It stays in ordinary
; RAM, so this build also runs on a 64 KB CoCo 2 with no GIME/MMU.
WIN             EQU     $4000
        ELSE
MMU_SLOT5       EQU     $FFA5
MMU_SLOT6       EQU     $FFA6
WIN             EQU     $A000
        ENDC
        IFDEF   SCUMM_V4
HDR             EQU     6               ; size u32 + 'WA': priority, restartable
        ELSE
HDR             EQU     4               ; size u16 + 2: priority, restartable
        ENDC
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
pcjr_silence    EXPORT
pcjr_resume     EXPORT
_gmc_detect     EXPORT
_pj_meter       EXPORT
_pj_meter_update EXPORT
        IFDEF   DRV_OVERLAY
        INCLUDE "syms.inc"              ; (the engine's, from its map: an overlay,
_pj_dev         EQU     _pj_dev_AT      ;  DRV_PCJR.BIN; these three live in the
_gmc_slot       EQU     _gmc_slot_AT    ;  engine, which is C's too)
q_pair          EQU     q_pair_AT
        ELSE
_pj_dev         EXPORT
_gmc_slot       EXPORT
q_pair          IMPORT
        ENDC
_pj_hdr         EXPORT
_pj_hz          EXPORT
pj_note_lengths IMPORT
pj_hull_offsets IMPORT
pj_hulls        IMPORT
pj_fm_lengths   IMPORT
pj_fm_offsets   IMPORT
pj_fm_table     IMPORT
pj_freqs        IMPORT

; ---- mapping ------------------------------------------------------------------
        IFNDEF  COCO2_DIRECT
map_in  LDA     MMU_SLOT5
        ANDA    #$3F
        STA     sv5
        LDA     MMU_SLOT6
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        STA     sv6
        LDA     pj_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        RTS
        ENDC

        IFDEF   COCO2_DIRECT
map_in  RTS
        ENDC

        IFNDEF  COCO2_DIRECT
map_out LDA     sv5
        STA     MMU_SLOT5
        LDA     sv6
        STA     MMU_SLOT6
        RTS
        ENDC

        IFDEF   COCO2_DIRECT
map_out RTS
        ENDC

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
        STB     pj_all                  ; (nonzero: a period of $FF is real)
        INC     pj_all
        CLR     acc
        LDX     #gshadow                ; (GMC: everything written afresh)
        LDB     #12
pb_gs   CLR     ,X
        COM     ,X+
        DECB
        BNE     pb_gs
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
        LDB     _pj_hdr
        ABX
        LEAX    10,X                    ; the four channels' first commands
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
        IFDEF   COCO2_DIRECT
        LDB     acc
        LDA     _pj_hz
        CMPA    #50
        BEQ     pt_pal
        ADDB    #56                     ; 236 source steps / 60 frames: 3 + 56/60
        CMPB    #60
        BLO     pt_n3
        SUBB    #60
        STB     acc
        LDB     #4
        BRA     pt_steps
pt_n3   STB     acc
        LDB     #3
        BRA     pt_steps
pt_pal  ADDB    #36                     ; 236 source steps / 50 frames: 4 + 36/50
        CMPB    #50
        BLO     pt_p4
        SUBB    #50
        STB     acc
        LDB     #5
        BRA     pt_steps
pt_p4   STB     acc
        LDB     #4
pt_steps STB    steps
pt_loop CLR     full
        LDB     steps
        CMPB    #1
        BNE     pt_do
        INC     full
pt_do   LBSR    step
        DEC     steps
        BNE     pt_loop
        ELSE
        LDB     acc
pt_acc  ADDB    #PLAYER_HZ-TICK_HZ*3    ; (236 = 3 x 60 + 56: three ticks, and
        CMPB    #TICK_HZ                ;  a fourth when the remainder's up)
        BLO     pt_3
        SUBB    #TICK_HZ
        STB     acc
        CLR     full
        LBSR    step
        BRA     pt_rest
pt_3    STB     acc
pt_rest CLR     full                    ; only the last step's pitch reaches
        LBSR    step                    ;  the chip (see next_freqs)
        LBSR    step
        INC     full
        LBSR    step
        ENDC
        LBSR    map_out
        TST     _pj_dev
        BEQ     pt_ay
        LBSR    out_gmc
        BRA     pt_done
pt_ay   LBSR    output
pt_done LDD     cur                     ; (Z: over)
        PULS    Y,U,PC
pt_over LBSR    pcjr_silence
        CLR     _pj_meter
        CLR     _pj_meter+1
        CLR     _pj_meter+2
        CLR     _pj_meter+3
        CLRA                            ; Z
        PULS    Y,U,PC

; Meter levels, 0-8, for the three tones and noise. Sample the source
; channels, not the chosen cartridge's output mapping.
_pj_meter_update
        LDU     #chans
        LDX     #_pj_meter
        LDB     #4
pm_lp   PSHS    B
        LDD     C_TIME,U
        BEQ     pm_off
        LDD     C_VOL,U
        BEQ     pm_off
        COMA
        LSRA
        LSRA
        LSRA
        LSRA                            ; A = source attenuation, 0-15
        COMA
        ANDA    #$0F                    ; loudness = 15 - attenuation
        INCA
        LSRA                            ; 0-8 cells, with 8 at full volume
        STA     ,X+
        BRA     pm_next
pm_off  CLR     ,X+
pm_next LEAU    CSIZE,U
        PULS    B
        DECB
        BNE     pm_lp
        RTS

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
        ; The pitch is worked out only where it can be heard: on a tick's
        ; last step, and on a channel's last step before its time is up (it
        ; may stop there, and keep this pitch).
        TST     full
        BNE     nf_calc
        LDX     C_TIME,U
        CMPX    #1
        BNE     nf_quiet
nf_calc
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
nf_quiet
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
        STB     ay_noise_mode
        ANDB    #3
        CMPB    #3
        BEQ     ou_n3
        LDX     #ay_noise_periods
        LDA     B,X
        BRA     ou_np
ou_n3   LDA     regs+5                  ; voice 3 divider, divided by two
        LDB     regs+4
        LSRA
        RORB
        TSTA
        BNE     ou_n31
        TFR     B,A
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
        BEQ     ou_free_found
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
        BRA     ou_vols

; As in vgm-conv, approximate periodic noise with a square wave.
; Use only an unused tone voice so percussion cannot replace a melody note.
ou_free_found
        LDB     ay_noise_mode
        BITB    #4
        BNE     ou_got
        PSHS    A
        LDB     nvol
        STB     A,X
        ASLA
        LDX     #regs
        LEAX    A,X
        LDB     ay_noise_mode
        ANDB    #3
        CMPB    #3
        BEQ     ou_period_tone
        ASLB
        LDY     #ay_periodic_periods
        LDD     B,Y
        BRA     ou_period_set
ou_period_tone
        LDA     regs+5
        LDB     regs+4
        LSLB
        ROLA
        LSLB
        ROLA
        LSLB
        ROLA
        LSLB
        ROLA
        CMPD    #4095
        BLS     ou_period_set
        LDD     #4095
ou_period_set
        CMPD    #0
        BNE     ou_period_nonzero
        INCB
ou_period_nonzero
        STB     ,X
        STA     1,X
        PULS    A
        LDX     #ay_tone_enable
        LDB     A,X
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
        TST     pj_all
        BNE     ou_wr
        CMPB    A,Y
        BEQ     ou_wn
ou_wr   STB     A,Y
        PSHS    A,X,Y
        PSHS    CC
        ORCC    #$50
        JSR     q_pair
        PULS    CC
        PULS    A,X,Y
ou_wn   INCA
        CMPA    #11
        BLO     ou_w
        CLR     pj_all
        RTS

ay_noise_periods
        FCB     7,15,31                 ; vgm-conv fixed white-noise map
ay_periodic_periods
        FDB     256,512,1024
ay_tone_enable
        FCB     $FE,$FD,$FB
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

; pcjr_silence: the device's voices off
pcjr_silence
        TST     _pj_dev
        LBNE    gmc_mute
silence LDD     #$0800
        BSR     sl_q
        LDD     #$0900
        BSR     sl_q
        LDD     #$0A00
sl_q    PSHS    CC
        ORCC    #$50
        JSR     q_pair
        PULS    CC,PC

; A paused demo silences the cartridge while the music state stays in RAM.
; Invalidate the output caches so its next tick restores every voice.
pcjr_resume
        LDX     #shadow
        LDB     #14
pr_ay   LDA     #$FF
        STA     ,X+
        DECB
        BNE     pr_ay
        LDX     #gshadow
        LDB     #8
pr_gmc  LDA     #$FF
        STA     ,X+
        LEAX    1,X
        DECB
        BNE     pr_gmc
        LDX     #gatt
        LDB     #4
pr_att  LDA     #$FF
        STA     ,X+
        LEAX    1,X
        DECB
        BNE     pr_att
        RTS

; SN76489 attenuation 0-15 (2 dB a step; 15 off) -> AY level (about 3 dB)
ay_levels
        FCB     15,14,14,13,12,12,11,10,10,9,8,8,7,6,6,0


; ---- the Games Master Cartridge: the SN76489 itself -------------------------
; Its chip is the PCjr's, at $FF41 in the GMC's Multi-Pak slot (SCS: $FF7F
; low bits, _gmc_slot), clocked at 4 MHz instead of 3.58: dividers x 1.1172
; (286/256) for the same pitch. A write needs 32 of its clocks (8 us)
; before the next. Only what changed is written; $FF7F is put back.

GMC_SND         EQU     $FF41
MPAK_SEL        EQU     $FF7F

gmc_sel LDA     MPAK_SEL
        STA     sv_sel
        ANDA    #$FC
        ORA     _gmc_slot
        STA     MPAK_SEL
        RTS

gmc_unsel
        LDA     sv_sel
        STA     MPAK_SEL
        RTS

; gmc_w: A to the chip, then the pause it needs
gmc_w   STA     GMC_SND
        NOP
        NOP
        NOP
        NOP
        NOP
        NOP
        RTS

gmc_mute
        LDA     _gmc_slot
        CMPA    #SID_CHIP
        LBEQ    sid_mute
        BSR     gmc_sel
        LDA     #$9F
        BSR     gmc_w
        LDA     #$BF
        BSR     gmc_w
        LDA     #$DF
        BSR     gmc_w
        LDA     #$FF
        BSR     gmc_w
        BSR     gmc_unsel
        LDX     #gshadow                ; (all to be written again)
        LDB     #12
gm_cl   CLR     ,X
        COM     ,X+
        DECB
        BNE     gm_cl
        RTS

out_gmc
        LDA     _gmc_slot
        CMPA    #SID_CHIP
        LBEQ    out_sid
        LBSR    gmc_sel
        LDU     #chans
        CLR     gv
og_lp   LDB     gv                      ; the pitch changed since it was sent?
        LSLB
        LDX     #gshadow
        ABX
        LDD     C_FREQ,U
        CMPD    ,X
        BEQ     og_vol                  ; (no: no scaling to do)
        STD     ,X
        LBSR    shr6                    ; divider = (freq >> 6) * 286 / 256
        STD     tmp
        LDA     tmp+1                   ; lo * 286 = lo * 256 + lo * 30
        LDB     #30
        MUL
        STD     tmp2w
        LDA     tmp                     ; hi * 30 * 256 ...
        LDB     #30
        MUL
        TFR     B,A
        CLRB
        ADDD    tmp2w
        TFR     A,B                     ; (/ 256)
        CLRA
        ADDD    tmp                     ; + divider
        CMPD    #1023
        BLS     og_dok
        LDD     #1023
og_dok  STD     tmp
        LDA     gv                      ; 1 vv 0 dddd, then 00 dddddd
        LDB     #$20
        MUL
        ORB     #$80
        LDA     tmp+1
        ANDA    #$0F
        PSHS    A
        ORB     ,S+
        TFR     B,A
        BSR     gmc_w
        LDD     tmp                     ; the top 6 bits
        LSRA
        RORB
        LSRA
        RORB
        LSRA
        RORB
        LSRA
        RORB
        TFR     B,A
        ANDA    #$3F
        BSR     gmc_w
og_vol  LBSR    att_raw                 ; A = attenuation 0-15
        LDX     C_FREQ,U                ; (below 64 the divider is 0: off)
        CMPX    #64
        BHS     og_von
        LDA     #15
og_von  BSR     og_att
        LEAU    CSIZE,U
        INC     gv
        LDA     gv
        CMPA    #3
        BLO     og_lp
        ; noise: 1110 0 f nn, f = white
        LDD     C_FREQ,U
        LBSR    shr6
        ANDB    #7
        TFR     B,A                     ; (bit 2 white, as the chip has it)
        ORA     #$E0
        LDX     #gshadow
        CMPA    6,X
        BEQ     og_natt
        STA     6,X
        BSR     gmc_w
og_natt LBSR    att_raw
        BSR     og_att
        LBRA    gmc_unsel

; og_att: A = attenuation for voice gv (3: noise), written if it changed
og_att  LDX     #gatt
        LDB     gv
        CMPA    B,X
        BEQ     oa_out
        STA     B,X
        LDB     gv                      ; 1 vv 1 aaaa
        PSHS    A
        LDA     #$20
        MUL
        ORB     #$90
        ORB     ,S+
        TFR     B,A
        LBRA    gmc_w
oa_out  RTS

; att_raw: U = channel -> A = the chip's attenuation (15 off)
att_raw LDD     C_TIME,U
        BEQ     ar_off
        LDD     C_VOL,U
        BEQ     ar_off
        COMA
        LSRA
        LSRA
        LSRA
        LSRA
        RTS
ar_off  LDA     #15
        RTS

; ---- _gmc_detect: the GMC's slot + 1, or 0 -------------------------------
; Ciaran Anscomb's method (2018): the single-bit sound line made an input,
; the chip's three tones played into the cartridge sound line, and the
; line sampled: a square wave reads high about half the time. Tried in each
; Multi-Pak slot but the one Disk BASIC left selected (the floppy
; controller's: $FF40-$FF41 are its registers there), and only with a
; Multi-Pak ($FF7F reads back what's written). $FF7F is put back.
PIA0_CA         EQU     $FF01
PIA0_CB         EQU     $FF03
PIA1_DB         EQU     $FF22
PIA1_CB         EQU     $FF23

_gmc_detect
        IFDEF   GMC_SLOT
        IFNE    GMC_SLOT
        PSHS    CC,Y,U
        ORCC    #$50
        LDA     #GMC_SLOT-1
        STA     _gmc_slot
        LBSR    gmc_mute
        LDB     #GMC_SLOT
        PULS    CC,Y,U,PC
        ENDC
        ENDC
        PSHS    CC,Y,U
        ORCC    #$50
        LDA     MPAK_SEL
        STA     sv_sel
        EORA    #$30                    ; a Multi-Pak? (the CTS bits)
        STA     MPAK_SEL
        LDB     MPAK_SEL
        LDA     sv_sel
        STA     MPAK_SEL
        EORB    sv_sel
        ANDB    #$33
        CMPB    #$30
        BNE     gd_none
        CLR     _gmc_slot               ; an xSID in any slot comes first
gd_sid  LDA     sv_sel                  ;  (not with the floppy controller
        ANDA    #3                      ;   there)
        CMPA    _gmc_slot
        BEQ     gd_sid_n
        LBSR    sid_probe
        BNE     gd_sid_y
gd_sid_n
        INC     _gmc_slot
        LDA     _gmc_slot
        CMPA    #4
        BLO     gd_sid
        BRA     gd_slots
gd_sid_y
        LDB     #SID_CHIP+1
        BRA     gd_out
gd_slots
        CLR     gv                      ; slot 0-3
gd_slot LDA     sv_sel
        ANDA    #3
        CMPA    gv
        BEQ     gd_next                 ; (the floppy controller's)
        LDA     gv
        STA     _gmc_slot
        BSR     gd_try
        CMPA    #$30
        BLO     gd_next
        CMPA    #$C0
        BHI     gd_next
        LDB     gv                      ; found
        INCB
        BRA     gd_out
gd_next INC     gv
        LDA     gv
        CMPA    #4
        BLO     gd_slot
gd_none CLRB
gd_out  LDA     sv_sel
        STA     MPAK_SEL
        PULS    CC,Y,U,PC

; gd_try: the test in slot _gmc_slot -> A = high samples of 256
gd_try  LDA     sv_sel
        ANDA    #$FC
        ORA     _gmc_slot
        STA     MPAK_SEL
        LBSR    gd_mute
        LDA     #$8F                    ; tones 1-3: divider $0E0F... (as his)
        LBSR    gmc_w
        LDA     #$0E
        LBSR    gmc_w
        LDA     #$AF
        LBSR    gmc_w
        LDA     #$0E
        LBSR    gmc_w
        LDA     #$CF
        LBSR    gmc_w
        LDA     #$0E
        LBSR    gmc_w
        LDA     #$90                    ; full volume
        LBSR    gmc_w
        LDA     #$B0
        LBSR    gmc_w
        LDA     #$D0
        LBSR    gmc_w
        LDA     PIA0_CA                 ; the mux: cartridge sound
        ANDA    #$F7
        STA     PIA0_CA
        LDA     PIA0_CB
        ORA     #$08
        STA     PIA0_CB
        LDA     PIA1_CB                 ; single-bit sound as an input
        ANDA    #$FB
        STA     PIA1_CB
        LDB     PIA1_DB
        ANDB    #$FD
        STB     PIA1_DB
        ORA     #$04
        STA     PIA1_CB
        LDB     PIA1_DB                 ; port high
        ORB     #$02
        STB     PIA1_DB
        LDB     PIA1_CB                 ; mux to the sound bus
        ORB     #$08
        STB     PIA1_CB
        CLRA
        STA     counter
gd_lp   LDB     PIA1_DB
        ANDB    #$02
        BEQ     gd_lo
        INC     counter
gd_lo   DECA
        BNE     gd_lp
        LDB     PIA1_CB                 ; mux off the sound bus
        ANDB    #$F7
        STB     PIA1_CB
        LDB     PIA1_DB                 ; port low
        ANDB    #$FD
        STB     PIA1_DB
        LDA     PIA1_CB                 ; single-bit sound an output again
        ANDA    #$FB
        STA     PIA1_CB
        LDB     PIA1_DB
        ORB     #$02
        STB     PIA1_DB
        ORA     #$04
        STA     PIA1_CB
        LDA     PIA0_CB                 ; the mux back to the DAC
        ANDA    #$F7
        STA     PIA0_CB
        BSR     gd_mute
        LDA     sv_sel
        STA     MPAK_SEL
        LDA     counter
        RTS

gd_mute LDA     #$9F
        LBSR    gmc_w
        LDA     #$BF
        LBSR    gmc_w
        LDA     #$DF
        LBSR    gmc_w
        LDA     #$FF
        LBRA    gmc_w

; ---- the xSID: the PCjr's sound as a SID's ----------------------------------
; The player runs as for the GMC ("chip" SID_CHIP in _gmc_slot: a SID in
; Multi-Pak slot 1). The SN76489's three tones are the SID's voices as square
; waves. It has no voice for noise: that takes a silent one, else the quietest
; if the noise is as loud. It has no volume per voice either: the envelope's
; sustain level is it, which can be lowered as it sounds but not raised, so a
; louder note starts the envelope again. Frequencies are for a 1 MHz SID.
SID_CHIP        EQU     4
SID             EQU     $FF40           ; (XSID_BASE)
NOISE           EQU     $81             ; control: waveform and gate
PULSE           EQU     $41

sid_sel LDA     MPAK_SEL
        STA     sv_sel
        ANDA    #$FC
        ORA     _gmc_slot
        STA     MPAK_SEL
        RTS

; sid_probe: Z clear if a SID answers in _gmc_slot: voice 3 making noise, its
; oscillator register changes from read to read
sid_probe
        BSR     sid_sel
        LDD     #$FFFF
        STD     SID+$0E
        LDA     #$80
        STA     SID+$12
        LDB     #64
sp_w    DECB
        BNE     sp_w
        CLR     gv                      ; changes seen in 16 reads, spaced out:
        LDB     #16                     ;  the noise shifts every 16 us
        LDA     SID+$1B
sp_r    LDX     #8                      ; (64 cycles, 36 us)
sp_dly  LEAX    -1,X
        BNE     sp_dly
        CMPA    SID+$1B
        BEQ     sp_same
        LDA     SID+$1B
        INC     gv
sp_same DECB
        BNE     sp_r
        CLR     SID+$12
        LBSR    gmc_unsel
        LDA     gv
        CMPA    #3                      ; 4 or more: Z clear
        BHI     sp_yes
        CLRA                            ; Z
sp_yes  RTS

sid_mute
        BSR     sid_sel
        CLR     SID+$04
        CLR     SID+$0B
        CLR     SID+$12
        CLR     SID+$06
        CLR     SID+$0D
        CLR     SID+$14
        LBSR    gmc_unsel
        LDX     #gshadow                ; (all to be written again)
        LDB     #12
sm_cl   CLR     ,X
        COM     ,X+
        DECB
        BNE     sm_cl
        RTS

; the registers that don't change
sid_init
        LDX     #SID
        LDB     #25
si_cl   CLR     ,X+
        DECB
        BNE     si_cl
        LDA     #$08                    ; pulse width: square
        STA     SID+$03
        STA     SID+$0A
        STA     SID+$11
        LDA     #$0F
        STA     SID+$18
        CLR     sid_ctl
        CLR     sid_ctl+1
        CLR     sid_ctl+2
        CLR     gatt                    ; levels: all 0, as just written
        CLR     gatt+1
        CLR     gatt+2
        RTS

out_sid LBSR    sid_sel
        LDA     gatt                    ; ($FF: not set up since it was muted)
        CMPA    #$FF
        BNE     os_run
        BSR     sid_init
os_run  LDU     #chans                  ; the attenuations, 15 off
        LDX     #vol
        CLR     gv
os_at   LBSR    att_raw
        LDY     C_FREQ,U                ; (below 64 the divider is 0: off)
        CMPY    #64
        BHS     os_on
        LDA     #15
os_on   STA     ,X+
        LEAU    CSIZE,U
        INC     gv
        LDA     gv
        CMPA    #3
        BLO     os_at
        LBSR    att_raw                 ; (U: the noise channel)
        STA     nvol
        LDA     #$FF                    ; which voice the noise takes
        STA     nvoice
        LDB     nvol
        CMPB    #15
        BHS     os_go
        LDX     #vol
        LDB     #2                      ; a silent one (the third first)
os_free LDA     B,X
        CMPA    #15
        BEQ     os_take
        DECB
        BPL     os_free
        CLRB                            ; none: the quietest
        LDA     1,X
        CMPA    ,X
        BLS     os_q1
        LDB     #1
os_q1   LDA     B,X
        CMPA    2,X
        BHS     os_q2
        LDB     #2
os_q2   LDA     B,X
        CMPA    nvol                    ; (not if it is louder than the noise)
        BLO     os_go
os_take STB     nvoice
        LDA     nvol
        STA     B,X
os_go   CLR     gv
os_v    LDB     gv
        CMPB    nvoice
        BEQ     os_noi
        LDA     #CSIZE
        MUL
        LDU     #chans
        LEAU    D,U
        LDA     #PULSE
        STA     wave
        LDD     C_FREQ,U
        BRA     os_key
os_noi  LDA     #NOISE                  ; its rate, or voice 3's pitch
        STA     wave
        LDD     chans+3*CSIZE+C_FREQ
        LBSR    shr6
        ANDB    #3
        STB     nrate
        CMPB    #3
        BNE     os_fix
        LDD     chans+2*CSIZE+C_FREQ
        CMPD    #64                     ; (divider 0: one key for all of it,
        BHS     os_key                  ;  which is not a fixed rate's)
        LDD     #3
        BRA     os_key
os_fix  CLRA                            ; keys 0-2: the fixed rates
os_key  STD     key
        LDB     gv                      ; the pitch or waveform changed?
        LSLB
        LDX     #gshadow
        ABX
        LDA     wave
        LDY     #sid_ctl
        LDB     gv
        CMPA    B,Y
        BNE     os_new
        LDD     key
        CMPD    ,X
        BEQ     os_lvl
os_new  LDD     key
        STD     ,X
        LBSR    sid_freq                ; D = the SID's frequency word
        BSR     sid_reg                 ; X = the voice's registers
        STB     ,X
        STA     1,X
        LDB     gv
        LDY     #sid_ctl
        LDA     wave
        STA     B,Y
        LDY     #gatt                   ; a silent voice not gated: the attack
        TST     B,Y                     ;  would be heard (os_lvl gates it)
        BNE     os_ctl
        DECA
os_ctl  STA     4,X
os_lvl  LDB     gv
        LDX     #vol
        LDA     B,X
        LDX     #sid_levels
        LDA     A,X                     ; the sustain level for it
        LDX     #gatt
        CMPA    B,X
        BEQ     os_next
        BLO     os_down
        STA     B,X                     ; louder: the envelope from the start
        BSR     sid_reg
        LDB     wave
        DECB                            ; (gate off)
        STB     4,X
        LSLA
        LSLA
        LSLA
        LSLA
        STA     6,X
        LDB     wave
        STB     4,X
        BRA     os_next
os_down STA     B,X
        BSR     sid_reg
        LSLA
        LSLA
        LSLA
        LSLA
        STA     6,X
os_next INC     gv
        LDA     gv
        CMPA    #3
        LBLO    os_v
        LBRA    gmc_unsel

; sid_reg: X = voice gv's registers (keeps D)
sid_reg PSHS    D
        LDA     gv
        LDB     #7
        MUL
        LDX     #SID
        ABX
        PULS    D,PC

; sid_freq: D = the frequency word for key and wave. A tone: 1876715 / divider
; (3579545 / 32 / divider Hz, x 2^24 / 1 MHz). Noise: the chip's three shift
; rates, or voice 3's pitch / 16.
sid_freq
        LDD     key
        LDA     wave
        CMPA    #NOISE
        BNE     sf_tone
        LDB     nrate
        CMPB    #3
        BEQ     sf_n3
        LSLB
        LDX     #sid_rates
        ABX
        LDD     ,X
        RTS
sf_n3   LDD     key
        BSR     sf_tone
        LSRA
        RORB
        LSRA
        RORB
        LSRA
        RORB
        LSRA
        RORB
        RTS
sf_tone LDD     key
        LBSR    shr6
        CMPD    #29
        BLO     sf_top
        STD     tmp                     ; the divider
        LDD     #$A2EB                  ; $1CA2EB = 1876715: the low word,
        STD     tmp2w                   ;  the high byte the first remainder
        LDD     #$001C
        LDX     #16
sf_div  LSL     tmp2w+1
        ROL     tmp2w
        ROLB
        ROLA
        CMPD    tmp
        BLO     sf_no
        SUBD    tmp
        INC     tmp2w+1
sf_no   LEAX    -1,X
        BNE     sf_div
        LDD     tmp2w
        RTS
sf_top  LDD     #$FFFF
        RTS

sid_rates
        FDB     7331,3666,1833          ; clock / 512, / 1024, / 2048
; attenuation (2 dB a step) -> sustain level (linear)
sid_levels
        FCB     15,12,9,8,6,5,4,3,2,2,2,1,1,1,1,0

; the resource's header: 4 (v1-v3: size u16 + 2) or 6 (v4: size u32 + tag)
_pj_hdr         FCB     HDR

; ---- state ---------------------------------------------------------------
chans           RMB     5*CSIZE         ; (a 5th: what $FD clears out of range)
cur             RMB     2               ; the resource playing (mapped), 0 none
pj_base         RMB     2
pj_blk          RMB     1
retaddr         RMB     2
acc             RMB     1
steps           RMB     1
full            RMB     1               ; this step is the tick's last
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
pj_all          RMB     1
shadow          RMB     14
ay_noise_mode   RMB     1
vol             RMB     3
nvol            RMB     1
        IFNDEF  DRV_OVERLAY
_pj_dev         RMB     1               ; 0 the AY (SSC), 1 the GMC's SN76489
_gmc_slot       RMB     1               ; the GMC's Multi-Pak slot (0-3)
        ENDC
_pj_hz          RMB     1               ; demo cadence: 50 PAL or 60 NTSC frames
_pj_meter       RMB     4               ; tone 1-3 and noise levels, 0-8
sv_sel          RMB     1
gv              RMB     1
tmp2w           RMB     2
gshadow         RMB     8               ; pitches sent 0-2 (words), noise control
gatt            RMB     4               ; attenuations 0-3
counter         RMB     1
nvoice          RMB     1               ; the SID voice the noise has ($FF none)
nrate           RMB     1
wave            RMB     1
key             RMB     2
sid_ctl         RMB     3               ; the waveforms sent

        ENDSECTION

