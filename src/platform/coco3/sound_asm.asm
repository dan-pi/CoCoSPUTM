; SPUTM-CoCo - sound effects on the 6-bit DAC: one voice run by a script
;
; Output: the GIME timer raises FIRQ at the sample rate; the FIRQ handler
; writes the next byte of a 256-byte ring buffer to the DAC at $FF20, or
; silence when the ring is empty. It never touches the MMU.
;
; The 60 Hz IRQ calls sound_refill, which
;   1. runs the sound's script for this tick (tools/coco3/gamesound.py
;      describes the commands): PLAY a sample, set RATE and VOL, WAIT,
;      STOP, JUMP, END;
;   2. fills the ring from the voice. A voice at rate 1.00 and full volume
;      is copied straight from the sample; anything else goes through the
;      synth loop, which steps through the sample in 8.8 fixed point and
;      looks each byte up in a volume table.
;
; Samples are reached through slots 5 and 6 ($A000-$DFFF), borrowed for
; the length of the refill and put back afterwards. The copy path maps the
; two blocks around its current position; the synth path maps the two
; blocks from the sample's start, so synth samples must lie within them
; (the converter places them so). Scripts never straddle a block.
;
; Ring indexes are kept XORed with $80: as signed 8-bit offsets from the
; middle of the ring they address ring+0..ring+255 with B,X indexing, and
; INC still wraps 255 -> 0. ring + (index XOR $80) is the byte's address.
;
; Bytes in the bank are ready for the DAC: 6-bit value in bits 7-2,
; bit 1 (RS-232 out) set.
;
; The synth loop patches its own immediate operands (step, end pointers)
; before each run.
;
; C interface (see sound.h):
;   void sound_hw_start(uint8_t bank_block, uint8_t script_hi, uint16_t script_lo);
;   void sound_hw_stop(void);
;   void sound_refill(void);         from the 60 Hz interrupt
;   extern uint8_t sound_state;      0 idle, 1 playing, 2 draining the ring
;   extern uint8_t sound_voltab[];   32 x 64 volume table, filled by sound.c
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

DAC             EQU     $FF20
PIA1_CB         EQU     $FF23
GIME_INIT0      EQU     $FF90
GIME_INIT1      EQU     $FF91
GIME_FIRQENR    EQU     $FF93
GIME_TIMER_HI   EQU     $FF94
GIME_TIMER_LO   EQU     $FF95
MMU_SLOT5       EQU     $FFA5
MMU_SLOT6       EQU     $FFA6
VEC_FIRQ        EQU     $FEF4
WIN             EQU     $A000           ; slots 5-6 while refilling
SCRIPT_WIN      EQU     $C000           ; slot 6 while running a script
SILENCE         EQU     $82
TIMER_COUNT     EQU     598             ; 3,579,545 Hz / ~600 = 5,966 Hz
FIRQ_TIMER      EQU     $20
REFILL_MAX      EQU     160             ; bytes per refill (one frame needs ~100)
NO_LOOP         EQU     $FFFF
UNIT            EQU     $0100
FULL            EQU     31

OP_END          EQU     0
OP_PLAY         EQU     1
OP_RATE         EQU     2
OP_VOL          EQU     3
OP_WAIT         EQU     4
OP_STOP         EQU     5
OP_JUMP         EQU     6

        SECTION code

_sound_hw_start         EXPORT
_sound_hw_stop          EXPORT
_sound_refill           EXPORT
_sound_firq             EXPORT
_sound_state            EXPORT
_sound_voltab           EXPORT
_gime_init0     IMPORT

; ---- FIRQ: one sample -------------------------------------------------------
_sound_firq
        PSHS    B,X
        LDB     GIME_FIRQENR            ; acknowledge
        LDB     rd_s
        CMPB    wr_s
        BEQ     firq_empty              ; nothing queued: hold silence
        LDX     #ring+128
        LDB     B,X
        STB     DAC
        INC     rd_s
        PULS    B,X
        RTI
firq_empty
        LDB     #SILENCE
        STB     DAC
        PULS    B,X
        RTI

; ---- sound_hw_start(bank_block, script_hi, script_lo) -----------------------
; Stack after PSHS Y,U: 0-3 Y,U, 4-5 return, 7 bank_block, 9 script_hi,
; 10-11 script_lo.
_sound_hw_start
        PSHS    Y,U
        ORCC    #$50
        LBSR    timer_off
        LDA     7,S
        STA     bank_blk
        LDB     9,S                     ; offset bits 23-16
        LDX     10,S                    ; offset bits 15-0
        LBSR    bank_addr               ; -> A = block, X = offset in block
        STA     scr_blk
        STX     scr_off
        LDD     #1                      ; skip the priority byte
        STD     pc_off
        CLR     wait_cnt
        CLR     scr_done
        CLR     v_on
        CLR     v_frac
        LDD     #UNIT
        STD     v_step
        LDA     #FULL
        STA     v_vol
        LDA     #$80                    ; empty ring: rd = wr = 0
        STA     rd_s
        STA     wr_s
        LDA     #1
        STA     _sound_state
        LBSR    tick                    ; first tick: start the voice
        LBSR    fill                    ; prime the ring before the first FIRQ
        ; FIRQ vector -> handler
        LDA     #$7E
        STA     VEC_FIRQ
        LDD     #_sound_firq
        STD     VEC_FIRQ+1
        ; timer: fast clock source, count, FIRQ on underflow
        LDA     #$20                    ; INIT1: TINS = 279 ns clock
        STA     GIME_INIT1
        LDA     _gime_init0
        ORA     #$10                    ; FEN
        STA     _gime_init0
        STA     GIME_INIT0
        LDA     #FIRQ_TIMER
        STA     GIME_FIRQENR
        LDD     #TIMER_COUNT
        STA     GIME_TIMER_HI
        STB     GIME_TIMER_LO
        LDA     PIA1_CB                 ; sound output on (CB2 high)
        ORA     #$08
        STA     PIA1_CB
        ANDCC   #$AF                    ; unmask IRQ and FIRQ
        PULS    Y,U,PC

; bank_addr: B:X = 24-bit offset into the bank -> A = physical block,
; X = offset within the block. Trashes B.
bank_addr
        PSHS    X
        LDA     ,S                      ; bits 15-8
        LSRA
        LSRA
        LSRA
        LSRA
        LSRA                            ; bits 15-13
        ASLB
        ASLB
        ASLB                            ; bits 20-16 -> block * 8
        PSHS    B
        ADDA    ,S+
        ADDA    bank_blk
        PSHS    A
        LDD     1,S
        ANDA    #$1F
        TFR     D,X
        PULS    A
        LEAS    2,S
        RTS

; ---- sound_hw_stop ----------------------------------------------------------
_sound_hw_stop
        PSHS    CC
        ORCC    #$50
        BSR     timer_off
        PULS    CC,PC

; timer_off: stop FIRQs, DAC to silence, state idle. Interrupts masked.
timer_off
        CLR     GIME_FIRQENR
        LDA     GIME_FIRQENR            ; drop anything pending
        CLR     GIME_TIMER_HI
        CLR     GIME_TIMER_LO
        LDA     #SILENCE
        STA     DAC
        CLR     _sound_state
        CLR     v_on
        RTS

; ---- sound_refill: from the 60 Hz IRQ ---------------------------------------
_sound_refill
        LDA     _sound_state
        BEQ     refill_rts
        CMPA    #2
        BNE     refill_run
        LDA     rd_s                    ; draining: stop once the ring is empty
        CMPA    wr_s
        BNE     refill_rts
        PSHS    CC
        ORCC    #$50
        BSR     timer_off
        PULS    CC
refill_rts
        RTS
refill_run
        PSHS    Y,U
        BSR     tick
        LBSR    fill
        LDA     scr_done                ; script over and voice silent:
        BEQ     refill_out              ; let the ring drain
        LDA     v_on
        BNE     refill_out
        LDA     #2
        STA     _sound_state
refill_out
        PULS    Y,U,PC

; ---- tick: run the script up to its next WAIT -------------------------------
tick
        LDA     scr_done
        LBNE    tick_rts
        LDA     wait_cnt
        BEQ     tick_run
        DECA
        STA     wait_cnt
        LBNE    tick_rts
tick_run
        LDA     MMU_SLOT6
        ANDA    #$3F
        PSHS    A
        LDA     scr_blk
        STA     MMU_SLOT6
        LDD     scr_off
        ADDD    #SCRIPT_WIN
        STD     scr_base
        ADDD    pc_off
        TFR     D,X
op_next
        LDA     ,X+
        BEQ     op_end
        CMPA    #OP_PLAY
        BEQ     op_play
        CMPA    #OP_RATE
        BEQ     op_rate
        CMPA    #OP_VOL
        BEQ     op_vol
        CMPA    #OP_WAIT
        BEQ     op_wait
        CMPA    #OP_STOP
        BEQ     op_stop
        CMPA    #OP_JUMP
        BEQ     op_jump
op_end                                  ; END (or anything unknown)
        LDA     #1
        STA     scr_done
        LDD     v_loop                  ; a looping voice stops now
        CMPD    #NO_LOOP
        BEQ     op_done
        CLR     v_on
        BRA     op_done
op_play
        LDB     ,X+
        PSHS    X
        LDX     ,X
        LBSR    bank_addr
        STA     v_blk
        STX     v_off
        PULS    X
        LEAX    2,X
        LDD     ,X++
        STD     v_len
        LDD     ,X++
        STD     v_loop
        CLR     v_pos
        CLR     v_pos+1
        CLR     v_frac
        LDA     #1
        STA     v_on
        BRA     op_next
op_rate
        LDD     ,X++
        STD     v_step
        BRA     op_next
op_vol
        LDA     ,X+
        STA     v_vol
        BRA     op_next
op_stop
        CLR     v_on
        BRA     op_next
op_jump
        LDD     ,X
        ADDD    scr_base
        TFR     D,X
        BRA     op_next
op_wait
        LDA     ,X+
        STA     wait_cnt
op_done
        TFR     X,D
        SUBD    scr_base
        STD     pc_off
        PULS    A
        STA     MMU_SLOT6
tick_rts
        RTS

; ---- fill: voice -> ring ----------------------------------------------------
; Copies or synthesizes until the ring is nearly full, the frame's quota is
; used or the voice stops. Puts slots 5 and 6 back as it found them.
; Trashes D, X, Y, U.
fill
        LDA     MMU_SLOT5
        ANDA    #$3F
        STA     saved5
        LDA     MMU_SLOT6
        ANDA    #$3F
        STA     saved6
        LDA     #REFILL_MAX
        STA     quota
fill_loop
        LDA     quota
        LBEQ    fill_done
        LDA     v_on
        LBEQ    fill_done
        ; n = min(room, quota, bytes to the end of the ring)
        LDA     rd_s
        SUBA    wr_s
        DECA
        LBEQ    fill_done
        CMPA    quota
        BLS     n1
        LDA     quota
n1      STA     run
        LDB     wr_s
        EORB    #$80                    ; ring index 0-255
        STB     ring_i
        NEGB                            ; 256 - index (0 means 256)
        BEQ     n2
        CMPB    run
        BHS     n2
        STB     run
n2      LDB     ring_i
        LDX     #ring
        ABX
        STX     run_ptr                 ; Y for this run
        ; choose the path
        LDD     v_step
        CMPD    #UNIT
        LBNE    synth
        LDA     v_vol
        CMPA    #FULL
        LBNE    synth

; -- copy path: rate 1.00, full volume --
        LDD     v_len
        SUBD    v_pos                   ; bytes left in the sample
        BNE     c1
        LBSR    sample_end
        BRA     fill_loop
c1      TSTA
        BNE     c2
        CMPB    run
        BHS     c2
        STB     run
c2      ; window at the block holding v_off + v_pos
        LDD     v_off
        ADDD    v_pos
        PSHS    CC                      ; carry = past 64K: 8 more blocks
        PSHS    D
        LSRA
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    v_blk
        PULS    X                       ; X = offset (unmasked)
        PULS    CC
        BCC     c3
        ADDA    #8
c3      STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        TFR     X,D
        ANDA    #$1F
        ADDD    #WIN
        TFR     D,X
        LDY     run_ptr
        LDB     run
        CLRA
        ADDD    run_ptr
        STD     copy_end+2              ; patch CMPY #
copy_loop
        LDA     ,X+
        STA     ,Y+
copy_end
        CMPY    #$0000
        BNE     copy_loop
        ; advance
        LDB     run
        CLRA
        ADDD    v_pos
        STD     v_pos
        LBSR    ring_advance
        LDD     v_pos
        CMPD    v_len
        LBNE    fill_loop
        LBSR    sample_end
        LBRA    fill_loop

; -- synth path: any rate, any volume --
synth
        LDA     v_blk                   ; the sample's two blocks
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        LDD     v_off
        ADDD    #WIN
        STD     s_base
        ADDD    v_len
        STD     s_end+1                 ; patch CMPX #end
        LDD     v_len
        SUBD    v_loop
        STD     s_looplen
        LDD     v_step
        STB     s_add+1                 ; patch ADDA #frac step
        STA     s_int+1                 ; patch LDB #whole step
        LDB     run
        CLRA
        ADDD    run_ptr
        STD     s_yend+2                ; patch CMPY #
        LDB     v_vol
        CLRA
        ASLB
        ROLA
        ASLB
        ROLA
        ASLB
        ROLA
        ASLB
        ROLA
        ASLB
        ROLA
        ASLB
        ROLA                            ; vol * 64
        ADDD    #_sound_voltab
        TFR     D,U
        LDD     s_base
        ADDD    v_pos
        TFR     D,X
        LDY     run_ptr
        LDA     v_frac
s_loop
        LDB     ,X
        LSRB
        LSRB
        LDB     B,U
        STB     ,Y+
s_add   ADDA    #$00
s_int   LDB     #$00
        ADCB    #0
        ABX
s_end   CMPX    #$0000
        BHS     s_wrap
s_next
s_yend  CMPY    #$0000
        BNE     s_loop
        BRA     s_done
s_wrap
        PSHS    A
        LDD     v_loop
        CMPD    #NO_LOOP
        BEQ     s_stop
        TFR     X,D
        SUBD    s_looplen
        TFR     D,X
        PULS    A
        BRA     s_next
s_stop
        PULS    A
        CLR     v_on                    ; one-shot sample finished
s_done
        STA     v_frac
        TFR     X,D
        SUBD    s_base
        STD     v_pos
        TFR     Y,D
        SUBD    run_ptr                 ; bytes made this run
        STB     run
        BSR     ring_advance
        LBRA    fill_loop

fill_done
        LDA     saved5
        STA     MMU_SLOT5
        LDA     saved6
        STA     MMU_SLOT6
        RTS

; ring_advance: `run` bytes were written: move wr_s on, use up quota.
ring_advance
        LDA     wr_s
        ADDA    run
        STA     wr_s
        LDA     quota
        SUBA    run
        STA     quota
        RTS

; sample_end: copy path reached the end: loop or stop the voice.
sample_end
        LDD     v_loop
        CMPD    #NO_LOOP
        BEQ     se_stop
        STD     v_pos
        RTS
se_stop
        CLR     v_on
        RTS

        ENDSECTION

        SECTION bss
_sound_state    RMB     1
rd_s            RMB     1
wr_s            RMB     1
bank_blk        RMB     1
scr_blk         RMB     1
scr_off         RMB     2
scr_base        RMB     2
pc_off          RMB     2
wait_cnt        RMB     1
scr_done        RMB     1
v_on            RMB     1
v_blk           RMB     1
v_off           RMB     2
v_len           RMB     2
v_loop          RMB     2
v_pos           RMB     2
v_frac          RMB     1
v_step          RMB     2
v_vol           RMB     1
quota           RMB     1
run             RMB     1
ring_i          RMB     1
run_ptr         RMB     2
s_base          RMB     2
s_looplen       RMB     2
saved5          RMB     1
saved6          RMB     1
ring            RMB     256
_sound_voltab   RMB     2048
        ENDSECTION
