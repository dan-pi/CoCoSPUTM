; SPUTM-CoCo - sound: effects on the 6-bit DAC (one voice run by a script)
; and music on a cartridge: the Speech/Sound Cartridge's AY-3-8913, or the
; SuperSprite FM+'s YM2413
;
; Output: the GIME timer raises FIRQ at the sample rate (5,966 Hz). While an
; effect plays, the FIRQ handler writes the next byte of a 256-byte ring
; buffer to the DAC at $FF20, or silence when the ring is empty. While music
; plays, it also feeds the cartridge: one byte from a 128-byte queue at a
; time, once the cartridge has reported ready ($FF7E bit 7) for SSC_SETTLE
; interrupts in a row, so the CPU never waits on it. It never touches the
; MMU. The timer runs only while an effect plays or a byte is waiting. The SuperSprite's YM2413 needs
; no queue: the 60 Hz tick writes it directly ($FF76 register, $FF77 value)
; with the short pauses the chip needs after each write.
;
; The CoCo's sound switch passes one source to the speaker: the DAC while an
; effect plays, the cartridge otherwise when music is on (sound_mux, which
; the joystick routine restores after a read).
;
; The 60 Hz IRQ calls sound_refill, which
;   1. runs the sound's script for this tick (tools/coco3/gamesound.py
;      describes the commands): PLAY a sample, set RATE and VOL, WAIT,
;      STOP, JUMP, END;
;   2. fills the ring from the voice. A voice at rate 1.00 and full volume
;      is copied straight from the sample; anything else goes through the
;      synth loop, which steps through the sample in 8.8 fixed point and
;      looks each byte up in a volume table;
;   3. runs the music stream for this tick (tools/coco3/aymusic.py describes
;      it), queueing AY register writes for the cartridge.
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
;   void music_hw_start(uint8_t bank_block, uint8_t stream_hi, uint16_t stream_lo);
;   void music_hw_stop(void);
;   extern uint8_t sound_state;      0 idle, 1 playing, 2 draining the ring
;   extern uint8_t sound_music_on;   1 while a music stream runs
;   extern uint8_t sound_music_dev;  where music goes: 1 Speech/Sound
;                                    Cartridge, 2 SuperSprite FM+ (only
;                                    when built with SUPERSPRITE_VM=1), 3 xSID
;                                    (XSID=1: a SID at XSID_BASE); set by
;                                    sound.c before music_hw_start)
;   extern uint8_t sound_mux;        0 DAC to the speaker, 1 cartridge
;   extern uint8_t sound_voltab[];   32 x 64 volume table, filled by sound.c
;   extern int8_t sound_mixtab[];    32 x 64: one voice's signed share of a mix
;   extern uint8_t sound_clamptab[]; 256: mix sum (offset 128) -> DAC byte
;
; Music on the DAC (for CoCos with no music cartridge) is a script that
; starts with MIX: four voices, each stepped through its own sample, are
; added together in a buffer, then clamped into the ring. That takes most
; of the CPU while it plays. Scripts may straddle blocks: each tick maps the
; two blocks holding the next command into slots 5-6.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

DAC             EQU     $FF20
PIA0_CA         EQU     $FF01
PIA0_CB         EQU     $FF03
PIA1_CB         EQU     $FF23
SSC_PORT        EQU     $FF7E
SSC_SETTLE      EQU     2               ; ready this many interrupts before a byte
OPLL_REG        EQU     $FF76           ; SuperSprite FM+ YM2413
OPLL_DATA       EQU     $FF77
DEV_SSC         EQU     1
DEV_SID         EQU     3               ; xSID (XSID=1): a SID at XSID_BASE
MPAK_SEL        EQU     $FF7F           ; Multi-Pak: bits 0-1 pick the slot
                                        ; that answers at $FF40-$FF5F
DEV_FM          EQU     2
DEV_MT32        EQU     5               ; (SCUMM_V3) an MT-32 on the MIDI Maestro
ACIA_ST         EQU     $FF6E
GIME_INIT0      EQU     $FF90
GIME_INIT1      EQU     $FF91
GIME_FIRQENR    EQU     $FF93
GIME_TIMER_HI   EQU     $FF94
GIME_TIMER_LO   EQU     $FF95
MMU_SLOT5       EQU     $FFA5
MMU_SLOT6       EQU     $FFA6
VEC_FIRQ        EQU     $FEF4
WIN             EQU     $A000           ; slots 5-6 while refilling
SILENCE         EQU     $82
TIMER_COUNT     EQU     598             ; 3,579,545 Hz / ~600 = 5,966 Hz
FIRQ_TIMER      EQU     $20
REFILL_MAX      EQU     160             ; bytes per refill (one frame needs ~100)
NO_LOOP         EQU     $FFFF
UNIT            EQU     $0100
FULL            EQU     31
QMASK           EQU     $3F             ; cartridge queue: 64 bytes
MUS_WIN         EQU     $C000           ; slot 6 while reading music
MUS_END         EQU     $FF
MUS_WAIT        EQU     $80

OP_END          EQU     0
OP_PLAY         EQU     1
OP_RATE         EQU     2
OP_VOL          EQU     3
OP_WAIT         EQU     4
OP_STOP         EQU     5
OP_JUMP         EQU     6
OP_VOICE        EQU     7
OP_MIX          EQU     8

; one voice (four of them; voice 0 is the effect voice)
V_ON            EQU     0
V_BLK           EQU     1
V_OFF           EQU     2
V_LEN           EQU     4
V_LOOP          EQU     6
V_POS           EQU     8
V_FRAC          EQU     10
V_STEP          EQU     11
V_VOL           EQU     13
VSIZE           EQU     14
NVOICES         EQU     4

        IFNDEF  DAC_SOUND
DAC_SOUND       EQU     0
        ENDC
        SECTION code

        IFNE    DAC_SOUND
_sound_hw_start         EXPORT
        ENDC
_sound_hw_stop          EXPORT
_sound_refill           EXPORT
        IMPORT  _sound_firq             ; sound_firq.asm (always mapped)
rd_s                    EXPORT
wr_s                    EXPORT
ring                    EXPORT
q_rd                    EXPORT
        IFNE    SSC_AY
        IMPORT  q
        ENDC
_ssc_sel                EXPORT
q_wr                    EXPORT
ssc_ok                  EXPORT
timer_on                EXPORT
        IFDEF   SCUMM_V3
        IMPORT  q_head                  ; sound_firq.asm: the MIDI queue
        IMPORT  q_tail
        ENDC
_sound_state            EXPORT
        IFNE    DAC_SOUND
_sound_voltab           EXPORT
_sound_mixtab           EXPORT
_sound_clamptab         EXPORT
        ENDC
_music_hw_start         EXPORT
_music_hw_stop          EXPORT
        IFNDEF  PCJR_MUSIC
PCJR_MUSIC      EQU     1               ; the DOS version's PCjr music (pcjr_player.asm)
        ENDC
        IFNE    PCJR_MUSIC
_pcjr_hw_start          EXPORT
_pcjr_fx_start          EXPORT
_pcjr_fx_stop           EXPORT
_pcjr_fx_on             EXPORT
; The PCjr player is an overlay (ovl_pcjr.asm) in the v2 games and in Loom and
; Indy 3 (whose AdLib effect player takes the same block, when there's FM);
; resident in Monkey Island.
        IFNDEF  SCUMM_V3
PJ_OVL          EQU     1
        ENDC
        IFDEF   SFX_OVL
PJ_OVL          EQU     1
        ENDC
        IFNDEF  PJ_OVL
pcjr_begin      IMPORT
pcjr_tick       IMPORT
pcjr_silence    IMPORT
_pj_dev         IMPORT
        ELSE
_pj_dev         EXPORT                  ; (v2: the player is an overlay: DRV_PCJR.BIN)
_gmc_slot       EXPORT
_gmc_detect     EXPORT
        ENDC
q_pair          EXPORT
        ENDC
        IMPORT  _sound_music_on         ; sound_firq.asm: read from any bank
        IFDEF   SCUMM_V3
; the v3 games' AdLib music on the SuperSprite FM+ (opll_player.asm) and
; Roland MT-32 music on the MIDI Maestro (mt32_player.asm)
; (overlays: only the one for the hardware found is loaded, ovl_*.asm)
_adlib_hw_start         EXPORT
_adlib_native_start     EXPORT
_mt32_hw_start          EXPORT
_midi_detect            EXPORT
_v3_drv_init            EXPORT
        ENDC
_sound_music_dev        EXPORT
_sound_mux              IMPORT
_gime_init0     IMPORT
        IFDEF   SPLIT_SCROLL
        IMPORT  split_phase
        IMPORT  _split_hoff
        IMPORT  _split_row0
        IMPORT  _split_rows
        IMPORT  _video_50hz
        IMPORT  _split_due
GIME_HOFF       EQU     $FF9F
        IFDEF   LOOM_TALL               ; 225 lines: vsync is 25 lines later
BLANK_60        EQU     37-1-3+1        ; (+1: SCREEN_LEAD, memmap.h)
ARM_LATE        EQU     3
BLANK_50        EQU     87-1-3+1
        ELSE
BLANK_60        EQU     62-1-3          ; lines from vsync to row 0, less one, and the
ARM_LATE        EQU     3               ;  lines the sound tick arms after it (sim)
BLANK_50        EQU     112-1-3
        ENDC
        ENDC

        IFNE    DAC_SOUND
; ---- sound_hw_start(bank_block, script_hi, script_lo) -----------------------
; Stack after PSHS Y,U: 0-3 Y,U, 4-5 return, 7 bank_block, 9 script_hi,
; 10-11 script_lo.
_sound_hw_start
        PSHS    Y,U
        ORCC    #$50
        LBSR    effect_off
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
        LBSR    all_off
        CLR     mix_mode
        LDX     #voices
        STX     cur_voice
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
        LBSR    mux_dac
        LBSR    timer_start
        ANDCC   #$AF                    ; unmask IRQ and FIRQ
        PULS    Y,U,PC
        ENDC

; timer_start: FIRQ handler in place, timer running, sound output on.
; Interrupts masked.
timer_start
        IFDEF   SPLIT_SCROLL
        LDA     split_phase             ; the split has the timer: it goes
        BNE     ts_out                  ;  over to the sound at its end
        ENDC
        LDA     timer_on
        BNE     ts_out
        LDA     #$7E
        STA     VEC_FIRQ
        LDD     #_sound_firq
        STD     VEC_FIRQ+1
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
        LDA     #1
        STA     timer_on
ts_out  LDA     PIA1_CB                 ; sound output on (CB2 high)
        ORA     #$08
        STA     PIA1_CB
        RTS

; timer_maybe_stop: FIRQs run only while an effect plays or bytes wait for
; the cartridge (or the MT-32): start them if bytes wait, stop them if not.
; (The FIRQ handler stops itself when it sends the last one.) Interrupts
; masked.
timer_maybe_stop
        IFDEF   SPLIT_SCROLL
        LDA     split_phase
        BNE     tm_out
        ENDC
        LDA     _sound_state
        BNE     tm_out
        LDA     q_rd
        CMPA    q_wr
        LBNE    timer_start
        IFDEF   SCUMM_V3
        LDA     q_head
        CMPA    q_tail
        LBNE    timer_start
        ENDC
        LDA     timer_on
        BEQ     tm_out
        CLR     GIME_FIRQENR
        LDA     GIME_FIRQENR            ; drop anything pending
        CLR     GIME_TIMER_HI
        CLR     GIME_TIMER_LO
        CLR     timer_on
tm_out  RTS

        IFDEF   SPLIT_SCROLL
; void split_arm(void): at each vsync, after any flip.
split_arm
        PSHS    CC
        ORCC    #$50
        LDA     #$80
        STA     GIME_HOFF               ; the top text rows
        TST     _split_rows             ; no picture: no split
        BEQ     sa_off
        CMPA    _split_hoff
        BNE     sa_on
sa_off
        TST     split_phase             ; no scroll: give the timer back
        BEQ     sa_out
        CLR     split_phase
        CLR     GIME_FIRQENR
        CLR     GIME_TIMER_HI
        CLR     GIME_TIMER_LO
        CLR     timer_on
        BRA     sa_out
sa_on   LDA     #$7E
        STA     VEC_FIRQ
        LDD     #_sound_firq
        STD     VEC_FIRQ+1
        CLR     GIME_INIT1              ; TINS = 0: count scanlines
        LDA     _gime_init0
        ORA     #$10                    ; FEN
        STA     _gime_init0
        STA     GIME_INIT0
        LDA     #1
        STA     split_phase
        STA     timer_on
        LDA     GIME_FIRQENR            ; drop anything pending
        LDA     #$20
        STA     GIME_FIRQENR
        LDB     #BLANK_60
        TST     _video_50hz
        BEQ     sa_top
        LDB     #BLANK_50
sa_top  CLRA
        ADDB    _split_row0
        ADCA    #0
        STB     GIME_TIMER_LO
        STA     GIME_TIMER_HI
sa_out  PULS    CC,PC
        ENDC

; mux_dac / mux_cart: which source reaches the speaker (PIA0 CB2, select 2).
mux_dac
        LDA     PIA0_CB
        ANDA    #$F7
        STA     PIA0_CB
        CLR     _sound_mux
        RTS
mux_cart
        LDA     PIA0_CA                 ; select 1 low, select 2 high
        ANDA    #$F7
        STA     PIA0_CA
        LDA     PIA0_CB
        ORA     #$08
        STA     PIA0_CB
        LDA     #1
        STA     _sound_mux
        RTS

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
        BSR     effect_off
        LBSR    timer_maybe_stop
        PULS    CC,PC

; effect_off: DAC to silence, effect idle, speaker back to the cartridge if
; music runs. Interrupts masked.
effect_off
        LDA     #SILENCE
        STA     DAC
        CLR     _sound_state
        IFNE    DAC_SOUND
        LBSR    all_off
        CLR     mix_mode
        ENDC
        LDA     _sound_music_on
        BEQ     eo_out
        LBSR    mux_cart
eo_out  RTS

; ---- sound_refill: from the 60 Hz IRQ ---------------------------------------
_sound_refill
        PSHS    Y,U
        IFDEF   SPLIT_SCROLL
        TST     _split_due
        BEQ     rf_armed
        CLR     _split_due
        LBSR    split_arm
rf_armed
        ENDC
        IFNE    DAC_SOUND
        LDA     _sound_state
        BEQ     refill_music
        CMPA    #2
        BNE     refill_run
        LDA     rd_s                    ; draining: stop once the ring is empty
        CMPA    wr_s
        BNE     refill_music
        PSHS    CC
        ORCC    #$50
        LBSR    effect_off
        PULS    CC
        BRA     refill_music
refill_run
        LBSR    tick
        LBSR    fill
        LDA     scr_done                ; script over and voices silent:
        BEQ     refill_music            ; let the ring drain
        LBSR    any_on
        BNE     refill_music
        LDA     #2
        STA     _sound_state
        ENDC
refill_music
        LBSR    music_tick
        IFNE    PCJR_MUSIC
        LBSR    pcjr_fx_tick            ; a PCjr effect (no DAC sound)
        ENDC
        PSHS    CC
        ORCC    #$50
        LBSR    timer_maybe_stop
        PULS    CC
        PULS    Y,U,PC

        IFNE    DAC_SOUND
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
        LDA     MMU_SLOT5
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        PSHS    A
        LDA     MMU_SLOT6
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        PSHS    A
        LDY     cur_voice
        LBSR    seek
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
        LBEQ    op_wait
        CMPA    #OP_STOP
        BEQ     op_stop
        CMPA    #OP_JUMP
        BEQ     op_jump
        CMPA    #OP_VOICE
        BEQ     op_voice
        CMPA    #OP_MIX
        BEQ     op_mix
op_end                                  ; END (or anything unknown)
        LDA     #1
        STA     scr_done
        LDA     mix_mode                ; music: everything stops
        BEQ     oe_fx
        LBSR    all_off
        BRA     op_done
oe_fx   LDD     v_loop                  ; effect: a looping voice stops now
        CMPD    #NO_LOOP
        BEQ     op_done
        CLR     v_on
        BRA     op_done
op_play
        LDB     ,X+
        PSHS    X
        LDX     ,X
        LBSR    bank_addr
        STA     V_BLK,Y
        STX     V_OFF,Y
        PULS    X
        LEAX    2,X
        LDD     ,X++
        STD     V_LEN,Y
        LDD     ,X++
        STD     V_LOOP,Y
        CLR     V_POS,Y
        CLR     V_POS+1,Y
        CLR     V_FRAC,Y
        LDA     #1
        STA     V_ON,Y
        LBRA    op_next
op_rate
        LDD     ,X++
        STD     V_STEP,Y
        LBRA    op_next
op_vol
        LDA     ,X+
        STA     V_VOL,Y
        LBRA    op_next
op_stop
        CLR     V_ON,Y
        LBRA    op_next
op_jump
        LDD     ,X
        STD     pc_off
        LBSR    seek
        LBRA    op_next
op_voice
        LDB     ,X+
        LDA     #VSIZE
        MUL
        ADDD    #voices
        TFR     D,Y
        STY     cur_voice
        LBRA    op_next
op_mix
        LDA     #1
        STA     mix_mode
        LBRA    op_next
op_wait
        LDA     ,X+
        STA     wait_cnt
op_done                                 ; pc_off = where X points, from the script start
        TFR     X,D
        SUBD    #WIN
        PSHS    D
        LDA     win_blk
        SUBA    scr_blk
        ASLA
        ASLA
        ASLA
        ASLA
        ASLA                            ; blocks * $2000, high byte
        ADDA    ,S
        STA     ,S
        PULS    D
        SUBD    scr_off
        STD     pc_off
        PULS    A
        STA     MMU_SLOT6
        PULS    A
        STA     MMU_SLOT5
tick_rts
        RTS

; seek: map the two blocks holding script offset pc_off into slots 5-6 and
; point X at it.
seek
        LDD     scr_off
        ADDD    pc_off
        PSHS    CC                      ; carry: 8 blocks further on
        PSHS    D
        LSRA
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    scr_blk
        PULS    X
        PULS    CC
        BCC     sk1
        ADDA    #8
sk1     STA     win_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        TFR     X,D
        ANDA    #$1F
        ADDD    #WIN
        TFR     D,X
        RTS

; any_on: A = non-zero if any voice is playing (flags set).
any_on
        LDA     voices+V_ON
        ORA     voices+VSIZE+V_ON
        ORA     voices+2*VSIZE+V_ON
        ORA     voices+3*VSIZE+V_ON
        RTS

; all_off: silence every voice.
all_off
        CLR     voices+V_ON
        CLR     voices+VSIZE+V_ON
        CLR     voices+2*VSIZE+V_ON
        CLR     voices+3*VSIZE+V_ON
        RTS

; ---- fill: voice -> ring ----------------------------------------------------
; Copies or synthesizes until the ring is nearly full, the frame's quota is
; used or the voice stops. Puts slots 5 and 6 back as it found them.
; Trashes D, X, Y, U.
fill
        LDA     MMU_SLOT5
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        STA     saved5
        LDA     MMU_SLOT6
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        STA     saved6
        ; quota: what was free in the ring as the refill starts, at most
        ; REFILL_MAX. Not more: the FIRQ frees a byte at a time while this
        ; runs, and chasing it costs whole frames in 1-2 byte runs.
        LDA     rd_s
        SUBA    wr_s
        DECA
        CMPA    #REFILL_MAX
        BLS     fq1
        LDA     #REFILL_MAX
fq1     STA     quota
        LDA     mix_mode
        LBNE    mix_fill
fill_loop
        LDA     quota
        LBEQ    fill_done
        LDA     v_on
        BNE     fl_on
        LDA     scr_done                ; voice stopped but the script runs:
        LBNE    fill_done               ; fill the gap with silence
        LBRA    fill_rest
fl_on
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
        LBSR    ring_advance
        LBRA    fill_loop


; ---- mix_fill: four voices added together (music on the DAC) ---------------
mix_fill
        LDA     quota
        LBEQ    fill_done
        LBSR    any_on                  ; nothing playing: rests are filled
        BNE     mf0                     ; with silence until the script ends,
        LDA     scr_done                ; so note timing doesn't drift
        LBNE    fill_done
mf0
        LDA     rd_s                    ; n = min(room, quota, ring end)
        SUBA    wr_s
        DECA
        LBEQ    fill_done
        CMPA    quota
        BLS     mf1
        LDA     quota
mf1     STA     run
        LDB     wr_s
        EORB    #$80
        STB     ring_i
        NEGB
        BEQ     mf2
        CMPB    run
        BHS     mf2
        STB     run
mf2     LDX     #mixbuf                 ; empty the mix
        LDB     run
mf_clr  CLR     ,X+
        DECB
        BNE     mf_clr
        LDY     #voices
mf_v    LDA     V_ON,Y
        BEQ     mf_vn
        PSHS    Y
        BSR     mix_voice
        PULS    Y
mf_vn   LEAY    VSIZE,Y
        CMPY    #voices+NVOICES*VSIZE
        BNE     mf_v
        LDX     #mixbuf                 ; clamp into the ring
        LDB     ring_i
        CLRA
        LDU     #ring
        LEAU    D,U
        LDY     #_sound_clamptab+128
        LDA     run
        STA     mcount
mf_k    LDB     ,X+
        LDB     B,Y
        STB     ,U+
        DEC     mcount
        BNE     mf_k
        LBSR    ring_advance
        LBRA    mix_fill

; mix_voice: add `run` samples of voice Y into mixbuf. The voice's sample
; lies in the two blocks from its start (slots 5-6). Patches its own
; immediates like the synth loop.
mix_voice
        STY     mv_ptr
        LDA     V_BLK,Y
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        LDD     V_OFF,Y
        ADDD    #WIN
        STD     s_base
        ADDD    V_LEN,Y
        STD     x_end+1
        LDD     V_LEN,Y
        SUBD    V_LOOP,Y
        STD     s_looplen
        LDD     V_STEP,Y
        STB     x_add+1
        STA     x_int+1
        LDB     run
        CLRA
        ADDD    #mixbuf
        STD     x_yend+2
        LDB     V_VOL,Y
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
        ADDD    #_sound_mixtab
        TFR     D,U
        LDD     s_base
        ADDD    V_POS,Y
        TFR     D,X
        LDA     V_FRAC,Y
        LDY     #mixbuf
x_loop  LDB     ,X
        LSRB
        LSRB
        LDB     B,U
        ADDB    ,Y
        STB     ,Y+
x_add   ADDA    #$00
x_int   LDB     #$00
        ADCB    #0
        ABX
x_end   CMPX    #$0000
        BHS     x_wrap
x_next
x_yend  CMPY    #$0000
        BNE     x_loop
        BRA     x_done
x_wrap  PSHS    A
        PSHS    Y
        LDY     mv_ptr
        LDD     V_LOOP,Y
        CMPD    #NO_LOOP
        BEQ     x_stop
        TFR     X,D
        SUBD    s_looplen
        TFR     D,X
        PULS    Y
        PULS    A
        BRA     x_next
x_stop  CLR     V_ON,Y                  ; one-shot sample over
        PULS    Y
        PULS    A
x_done  LDY     mv_ptr
        STA     V_FRAC,Y
        TFR     X,D
        SUBD    s_base
        STD     V_POS,Y
        RTS

fill_done
        LDA     saved5
        STA     MMU_SLOT5
        LDA     saved6
        STA     MMU_SLOT6
        RTS

; fill_rest: silence into the ring (a gap in a running script).
fill_rest
        LDA     rd_s
        SUBA    wr_s
        DECA
        LBEQ    fill_done
        CMPA    quota
        BLS     fr1
        LDA     quota
fr1     STA     run
        LDB     wr_s
        EORB    #$80
        NEGB
        BEQ     fr2
        CMPB    run
        BHS     fr2
        STB     run
fr2     LDB     wr_s
        EORB    #$80
        CLRA
        LDX     #ring
        LEAX    D,X
        LDA     #SILENCE
        LDB     run
fr3     STA     ,X+
        DECB
        BNE     fr3
        BSR     ring_advance
        LBRA    fill_loop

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
        ENDC

; ---- music_hw_start(bank_block, stream_hi, stream_lo) -----------------------
; Stack after PSHS Y,U: 0-3 Y,U, 4-5 return, 7 bank_block, 9 stream_hi,
; 10-11 stream_lo. Stream: priority, flags, loop offset (u16), records.
_music_hw_start
        PSHS    Y,U
        ORCC    #$50
        LBSR    music_off
        LDA     7,S
        STA     bank_blk
        LDB     9,S
        LDX     10,S
        LBSR    bank_addr               ; A = block, X = offset in block
        STA     m_lblk                  ; stream start for now
        STX     m_loff
        LDA     MMU_SLOT6
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        PSHS    A
        LDA     m_lblk
        STA     m_blk
        STA     MMU_SLOT6
        LEAX    MUS_WIN,X
        LBSR    m_get                   ; priority (unused here)
        LBSR    m_get
        STA     m_flags
        LBSR    m_get
        PSHS    A
        LBSR    m_get
        TFR     A,B
        PULS    A                       ; D = loop offset
        PSHS    X
        ADDD    m_loff                  ; loop point = start + offset
        STD     m_loff
        PULS    X
        LEAX    -MUS_WIN,X
        STX     m_off                   ; first record
lp_norm LDD     m_loff                  ; bring the loop point into its block
        CMPD    #$2000
        BLO     lp_ok
        SUBD    #$2000
        STD     m_loff
        INC     m_lblk
        BRA     lp_norm
lp_ok   PULS    A
        STA     MMU_SLOT6
        CLR     m_wait
        LDA     #1
        STA     _sound_music_on
        LDA     _sound_state            ; an effect has the speaker until it ends
        BNE     mh_timer
        LBSR    mux_cart
mh_timer
        LDA     _sound_music_dev
        CMPA    #DEV_SSC
        BNE     mh_out
        LBSR    timer_start
mh_out
        ANDCC   #$AF
        PULS    Y,U,PC

        IFNE    PCJR_MUSIC
; ---- pcjr_hw_start(bank_block, res_hi, res_lo) -------------------------------
; Music as the DOS version's PCjr resource, played by pcjr_player.asm on
; the Speech/Sound Cartridge. Stack as music_hw_start's.
_pcjr_hw_start
        PSHS    Y,U
        ORCC    #$50
        LBSR    music_off
        LDA     7,S
        STA     bank_blk
        LDB     9,S
        LDX     10,S
        LBSR    bank_addr               ; A = block, X = offset in block
        LBSR    pcjr_begin
        LDA     #1
        STA     m_pcjr
        STA     _sound_music_on
        LDA     _sound_state            ; an effect has the speaker until it ends
        BNE     pj_timer
        LBSR    mux_cart
pj_timer
        TST     _pj_dev                 ; the AY: through the queue, fed by FIRQ
        BNE     pj_out                  ; (the GMC is written at once)
        LBSR    timer_start
pj_out
        ANDCC   #$AF
        PULS    Y,U,PC
        ENDC

; ---- music_hw_stop ------------------------------------------------------------
_music_hw_stop
        PSHS    CC
        ORCC    #$50
        BSR     music_off
        LBSR    timer_maybe_stop
        PULS    CC,PC

; music_off: stop the stream and queue silence for the cartridge.
; Interrupts masked.
music_off
        LDA     _sound_music_on
        LBEQ    mo_out
        CLR     _sound_music_on
        IFDEF   SCUMM_V3
        CLR     m_adlib                 ; (AdLib: the FM keys off below)
        TST     m_mt32
        BEQ     mo_nmt
        CLR     m_mt32
        LBSR    midi_silence            ; every channel's notes off
        BRA     mo_mux
mo_nmt
        ENDC
        IFNE    PCJR_MUSIC
        TST     m_pcjr
        BEQ     mo_npj
        CLR     m_pcjr
        TST     _pj_dev
        BEQ     mo_npj
        LBSR    pcjr_silence            ; the GMC: its voices off
        BRA     mo_mux
mo_npj
        ENDC
        IFNE    XSID
        LDA     _sound_music_dev
        CMPA    #DEV_SID
        BEQ     mo_sid
        ENDC
        IFNE    SUPERSPRITE_VM
        LDA     _sound_music_dev
        CMPA    #DEV_FM
        BEQ     mo_fm
        ENDC
        LDD     #$0800                  ; AY volumes A, B, C to 0
        BSR     q_pair
        LDD     #$0900
        BSR     q_pair
        LDD     #$0A00
        BSR     q_pair
        BRA     mo_mux
        IFNE    SUPERSPRITE_VM
mo_fm   LDD     #$0E00                  ; YM2413: drums off, keys off
        BSR     fm_write
        LDA     #$20
mo_key  CLRB
        PSHS    A
        BSR     fm_write
        PULS    A
        INCA
        CMPA    #$29
        BNE     mo_key
        ENDC
        IFNE    XSID
        BRA     mo_mux
mo_sid  LDX     #XSID_BASE              ; SID: gates off, volume 0
        LBSR    sid_slot
        CLR     $04,X
        CLR     $0B,X
        CLR     $12,X
        CLR     $18,X
        LBSR    sid_unslot
        BRA     mo_mux
; sid_slot: point the Multi-Pak's $FF40-$FF5F at the xSID's slot, keeping
; the other bits (what's selected is put back by sid_unslot: the floppy
; controller's slot, normally). Keeps A and B.
sid_slot
        PSHS    A
        LDA     MPAK_SEL
        STA     sid_saved
        ANDA    #$FC
        ORA     #XSID_SLOT
        STA     MPAK_SEL
        PULS    A,PC
sid_unslot
        PSHS    A
        LDA     sid_saved
        STA     MPAK_SEL
        PULS    A,PC
sid_saved       RMB     1
        ENDC
mo_mux
        LDA     _sound_state
        BNE     mo_out
        LBSR    mux_dac
mo_out  RTS

        IFNE    SUPERSPRITE_VM
fm_write        EXPORT
; fm_write: YM2413 register A = value B. The chip needs 12 of its clocks
; (3.4 us) after the register number and 84 (23.5 us, 42 CPU cycles) after
; the value. Trashes A.
fm_write
        STA     OPLL_REG
        NOP
        NOP
        NOP
        NOP                             ; (6 NOPs: enough on a 6309 in
        NOP                             ;  native mode, where they take 1
        NOP                             ;  cycle each)
        STB     OPLL_DATA
        LDA     #11                     ; 11 x 4 cycles or more (6309 native: 4)
fw_wait DECA
        BNE     fw_wait
        RTS
        ENDC

; q_pair: queue register A = value B for the cartridge (dropped if full).
q_pair
        PSHS    B
        LDB     q_rd                    ; room for both? half a pair would
        SUBB    q_wr                    ;  put the cartridge out of step
        DECB
        ANDB    #QMASK
        CMPB    #2
        BHS     qp_two
        PULS    B,PC
qp_two  BSR     q_put
        PULS    A
q_put
        PSHS    X,B
        LDB     q_wr
        INCB
        ANDB    #QMASK
        CMPB    q_rd
        BEQ     qp_full
        LDX     #q
        PSHS    B
        LDB     q_wr
        STA     B,X
        PULS    B
        STB     q_wr
qp_full PULS    X,B,PC

; m_get: next stream byte at X (in slot 6), moving to the next block at its
; end. Returns it in A.
m_get
        LDA     ,X+
        CMPX    #MUS_WIN+$2000
        BLO     mg_out
        LDX     #MUS_WIN
        INC     m_blk
        PSHS    A
        LDA     m_blk
        STA     MMU_SLOT6
        PULS    A
mg_out  RTS

; ---- music_tick: one tick of the stream ---------------------------------------
music_tick
        LDA     _sound_music_on
        BEQ     mt_rts
        IFDEF   SCUMM_V3
        LBSR    v3_music_tick           ; C set: v3 music, its tick done
        BCS     mt_rts
        ENDC
        IFNE    PCJR_MUSIC
        TST     m_pcjr
        BEQ     mt_stream
        LBSR    pcjr_tick               ; the PCjr player: Z when it's over
        BNE     mt_rts
        PSHS    CC
        ORCC    #$50
        LBSR    music_off
        PULS    CC,PC
mt_stream
        ENDC
        LDA     m_wait
        BEQ     mt_run
        DEC     m_wait
mt_rts  RTS
mt_run
        LDA     MMU_SLOT6
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        PSHS    A
        LDA     m_blk
        STA     MMU_SLOT6
        LDX     m_off
        LEAX    MUS_WIN,X
mt_rec  BSR     m_get
        CMPA    #MUS_END
        BEQ     mt_end
        BITA    #MUS_WAIT
        BEQ     mt_writes
        ANDA    #$7F
        DECA
        STA     m_wait
        BRA     mt_done
mt_writes
        PSHS    A                       ; pair count
mt_pair BSR     m_get
        PSHS    A
        BSR     m_get
        TFR     A,B
        PULS    A
        IFNE    XSID
        PSHS    A
        LDA     _sound_music_dev
        CMPA    #DEV_SID
        PULS    A
        BNE     mt_nsid
        PSHS    X                       ; a SID takes writes at once, in
        LDX     #XSID_BASE              ;  its Multi-Pak slot (XSID_SLOT)
        LBSR    sid_slot
        STB     A,X
        LBSR    sid_unslot
        PULS    X
        BRA     mt_next
mt_nsid
        ENDC
        IFNE    SUPERSPRITE_VM
        PSHS    A
        LDA     _sound_music_dev
        CMPA    #DEV_FM
        PULS    A
        BNE     mt_ssc
        LBSR    fm_write
        BRA     mt_next
        ENDC
mt_ssc  PSHS    CC                      ; the FIRQ reads the queue
        ORCC    #$50
        LBSR    q_pair
        PULS    CC
mt_next DEC     ,S
        BNE     mt_pair
        LEAS    1,S
        BRA     mt_done
mt_end  LDA     m_flags
        BITA    #1
        BEQ     mt_stop
        LDA     m_lblk                  ; back to the loop point
        STA     m_blk
        STA     MMU_SLOT6
        LDX     m_loff
        LEAX    MUS_WIN,X
        BRA     mt_rec
mt_stop
        PSHS    CC
        ORCC    #$50
        LBSR    music_off
        PULS    CC
        PULS    A
        STA     MMU_SLOT6
        RTS
mt_done
        LEAX    -MUS_WIN,X
        STX     m_off
        PULS    A
        STA     MMU_SLOT6
        RTS

        IFDEF   SCUMM_V3
; ---- adlib_hw_start / mt32_hw_start(bank_block, res_hi, res_lo) --------------
; Music as the v3 game's AdLib track (adlibsound.py's form) on the YM2413,
; or its Roland track (rolandsound.py's form, ending 00) for the MT-32.
; Stack as music_hw_start's.
_adlib_hw_start
        PSHS    Y,U
        ORCC    #$50
        LBSR    music_off
        LDA     7,S
        STA     bank_blk
        LDB     9,S
        LDX     10,S
        LBSR    bank_addr               ; A = block, X = offset in block
        LBSR    adlib_begin
        LDA     #1
        STA     m_adlib
        STA     _sound_music_on
        LDA     _sound_state            ; an effect has the speaker until it ends
        BNE     ah_out
        LBSR    mux_cart
ah_out  ANDCC   #$AF
        PULS    Y,U,PC

; adlib_native_start(block): the AdLib music in the game's own resource, in
; the sound area from `block`, converted by the driver as it starts; 1 if it
; plays (B), 0 if that sound is not AdLib music.
_adlib_native_start
        PSHS    Y,U
        ORCC    #$50
        LDA     7,S
        STA     bank_blk
        CLRB
        LDX     #0
        LBSR    bank_addr               ; A = block, X = offset in block
        PSHS    A,X
        CLRB                            ; first: is it AdLib music?
        LBSR    adlib_native
        TSTA
        PULS    A,X
        BEQ     an_no
        ORCC    #$50
        PSHS    A,X
        LBSR    music_off
        PULS    A,X
        LDB     #1
        LBSR    adlib_native
        TSTA
        BEQ     an_no
        LDA     #1
        STA     m_adlib
        STA     _sound_music_on
        LDA     _sound_state
        BNE     an_ok
        LBSR    mux_cart
an_ok   ANDCC   #$AF
        LDB     #1
        PULS    Y,U,PC
an_no   ANDCC   #$AF
        CLRB
        PULS    Y,U,PC

_mt32_hw_start
        PSHS    Y,U
        ORCC    #$50
        LBSR    music_off
        LDA     7,S
        STA     bank_blk
        LDB     9,S
        LDX     10,S
        LBSR    bank_addr
        LDY     #$FFFF                  ; (the track ends with its 00)
        LBSR    midi_begin
        LDA     #1
        STA     m_mt32
        STA     _sound_music_on
        LBSR    timer_start             ; the FIRQ sends the MIDI bytes
        ANDCC   #$AF
        PULS    Y,U,PC

; ---- the driver overlay (ovl_adlib.asm / ovl_mt32.asm) ----------------------
; Loaded at $9000 with block $3E in slot 4 (past the v3 object table):
; each stub maps it there, calls its table, and puts slot 4 back; A, B, X,
; Y go in, A and CC come back.
OVL_BLK         EQU     $3E
OVL_AT          EQU     $9000
MMU_SLOT4       EQU     $FFA4
ovl_call
        PSHS    B,A                     ; S: A B ret(the stub's) ret
        LDA     MMU_SLOT4
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        PSHS    A                       ; S: slot4 A B ...
        LDA     #OVL_BLK
        STA     MMU_SLOT4
        LDD     1,S
        JSR     [ovl_to]
        PSHS    CC,A                    ; S: CC A slot4 A B ...
        LDA     2,S
        STA     MMU_SLOT4
        PULS    CC,A
        LEAS    3,S
        RTS
ovl_to  RMB     2
_v3_drv_init
        PSHS    X
        LDX     #OVL_AT+0
        BRA     ovl_go
adlib_begin
midi_begin
        PSHS    X
        LDX     #OVL_AT+3
        BRA     ovl_go
adlib_native
        PSHS    X
        LDX     #OVL_AT+12
        BRA     ovl_go
adlib_tick
midi_tick
        PSHS    X
        LDX     #OVL_AT+6
        BRA     ovl_go
adlib_silence
midi_silence
        PSHS    X
        LDX     #OVL_AT+9
ovl_go  STX     ovl_to                  ; (X as it came, for the driver)
        PULS    X
        BRA     ovl_call

        IFDEF   SFX_OVL
; uint8_t sfx_call(uint8_t op, uint8_t arg, uint16_t p): the AdLib effects'
; overlay (sfx_ovl.c, DRV_SFX.BIN), in block SFX_BLK at $8000; IRQ masked
SFX_BLK         EQU     $34             ; memmap.h: BLK_SFX_DRV
_sfx_call       EXPORT
_sfx_shared     EXPORT
_sfx_call
        PSHS    CC
        ORCC    #$10
        LDA     MMU_SLOT4
        ANDA    #$3F
        PSHS    A                       ; S: slot4 CC ret op arg p
        LDA     #SFX_BLK
        STA     MMU_SLOT4
        LDD     8,S
        PSHS    D
        LDD     8,S
        PSHS    D
        LDD     8,S
        PSHS    D
        JSR     $8000
        LEAS    6,S
        LDA     5,S                     ; an effect starting: the cartridge is heard
        CMPA    #1                      ; (op 1: OP_START)
        BNE     sc_out
        TSTB
        BEQ     sc_out
        LDA     _sound_state
        BNE     sc_out
        PSHS    B
        LBSR    mux_cart
        PULS    B
sc_out  PULS    A
        STA     MMU_SLOT4
        PULS    CC,PC
_sfx_shared     RMB     4               ; the voices effects have (sfx_ovl.c)
        ENDC

; v3_music_tick: the AdLib or MT-32 player's tick, C set if one runs (and
; the music turned off when it ends); C clear for the other music
v3_music_tick
        TST     m_adlib
        BEQ     vt_nad
        LBSR    adlib_tick              ; Z when it's over
        BRA     vt_end
vt_nad  TST     m_mt32
        BEQ     vt_no
        LBSR    midi_tick
vt_end  BNE     vt_yes
        PSHS    CC
        ORCC    #$50
        LBSR    music_off
        PULS    CC
vt_yes  ORCC    #$01
        RTS
vt_no   ANDCC   #$FE
        RTS

; midi_detect: B = 1 if a MIDI Maestro's 6850 answers at $FF6E (after a
; master reset: transmit register empty, nothing received), else 0
_midi_detect
        LDA     #$03
        STA     ACIA_ST
        LDA     ACIA_ST
        ANDA    #$03
        CMPA    #$02
        BNE     md_no
        LDB     #1                      ; (its driver's init once it's loaded)
        RTS
md_no   CLRB
        RTS
        ENDC

        IFNE    PCJR_MUSIC
        IFDEF   PJ_OVL
; ---- the PCjr player as an overlay (ovl_pcjr.asm) ----------------------------
; DRV_PCJR.BIN is loaded into block PJ_BLK at start-up (sound.c) and runs at
; $8000 with that block in slot 4: each stub maps it, calls its table
; ($8000: detect, begin, tick, silence) and puts slot 4 back. A, B, X, Y go
; in; A, B, X, Y and CC come back.
PJ_BLK          EQU     $34             ; memmap.h: BLK_PCJR_DRV
PJ_AT           EQU     $8000
_pj_dev         RMB     1               ; 0 the AY (SSC), 1 the GMC's SN76489
_gmc_slot       RMB     1               ; the GMC's Multi-Pak slot (0-3)
pj_to           RMB     2
pj_call
        PSHS    B,A
        LDA     $FFA4
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        PSHS    A
        LDA     #PJ_BLK
        STA     $FFA4
        LDD     1,S
        JSR     [pj_to]
        PSHS    CC,A
        LDA     2,S
        STA     $FFA4
        PULS    CC,A
        LEAS    3,S
        RTS
_gmc_detect
        PSHS    X
        LDX     #PJ_AT+0
        BRA     pj_go
pcjr_begin
        PSHS    X
        LDX     #PJ_AT+3
        BRA     pj_go
pcjr_tick
        PSHS    X
        LDX     #PJ_AT+6
        BRA     pj_go
pcjr_silence
        PSHS    X
        LDX     #PJ_AT+9
pj_go   STX     pj_to
        PULS    X
        BRA     pj_call
        ENDC
        ENDC


        IFNE    PCJR_MUSIC
; ---- pcjr_fx_start(bank_block, res_hi, res_lo) / pcjr_fx_stop ---------------
; An effect as the DOS version's PCjr resource, for a CoCo without DAC
; sound (sound.c has decided it may take the chip: pj_dev set). It plays
; beside music on another device; music on the same chip was stopped.
; Stack as music_hw_start's.
_pcjr_fx_start
        PSHS    Y,U
        ORCC    #$50
        TST     m_pcjr                  ; (the player was the music's: it's stopped)
        BEQ     pf_go
        LBSR    music_off
pf_go   LDA     7,S
        STA     bank_blk
        LDB     9,S
        LDX     10,S
        LBSR    bank_addr               ; A = block, X = offset in block
        LBSR    pcjr_begin
        LDA     #1
        STA     _pcjr_fx_on
        LBSR    mux_cart
        TST     _pj_dev                 ; the AY: through the queue, fed by FIRQ
        BNE     pf_out
        LBSR    timer_start
pf_out  ANDCC   #$AF
        PULS    Y,U,PC

_pcjr_fx_stop
        PSHS    CC
        ORCC    #$50
        LDA     _pcjr_fx_on
        BEQ     ps_out
        CLR     _pcjr_fx_on
        TST     _pj_dev
        BEQ     ps_ay
        LBSR    pcjr_silence            ; the GMC: its voices off
        BRA     ps_out
ps_ay   LDD     #$0800                  ; the AY: volumes A, B, C to 0
        LBSR    q_pair
        LDD     #$0900
        LBSR    q_pair
        LDD     #$0A00
        LBSR    q_pair
ps_out  PULS    CC,PC

; pcjr_fx_tick: the effect's tick; off when it ends
pcjr_fx_tick
        TST     _pcjr_fx_on
        BEQ     pt_rts
        LBSR    pcjr_tick               ; Z when it's over
        BNE     pt_rts
        LBRA    _pcjr_fx_stop
pt_rts  RTS

_pcjr_fx_on     RMB     1               ; a PCjr effect is playing
        ENDC

        IFNE    DAC_SOUND
; Tables used only by this code and sound.c: in the engine they live in
; the sound bank with the code (RAM, filled by sound.c), not in the
; crowded always-mapped data.
_sound_voltab   RMB     2048
_sound_mixtab   RMB     2048
_sound_clamptab RMB     256
mixbuf          RMB     REFILL_MAX
        ENDC
; the player's other state, also only used here and by sound.c
        IFEQ    SSC_AY
q               RMB     QMASK+1         ; (no cartridge: never read)
        ENDC
bank_blk        RMB     1
scr_blk         RMB     1
scr_off         RMB     2
pc_off          RMB     2
wait_cnt        RMB     1
scr_done        RMB     1
voices          RMB     NVOICES*VSIZE
v_on            EQU     voices+V_ON
v_blk           EQU     voices+V_BLK
v_off           EQU     voices+V_OFF
v_len           EQU     voices+V_LEN
v_loop          EQU     voices+V_LOOP
v_pos           EQU     voices+V_POS
v_frac          EQU     voices+V_FRAC
v_step          EQU     voices+V_STEP
v_vol           EQU     voices+V_VOL
cur_voice       RMB     2
mix_mode        RMB     1
win_blk         RMB     1
mv_ptr          RMB     2
mcount          RMB     1
quota           RMB     1
run             RMB     1
ring_i          RMB     1
run_ptr         RMB     2
s_base          RMB     2
s_looplen       RMB     2
saved5          RMB     1
saved6          RMB     1
_sound_music_dev RMB    1
m_flags         RMB     1
m_wait          RMB     1
m_blk           RMB     1
m_off           RMB     2
m_lblk          RMB     1
m_loff          RMB     2
m_pcjr          RMB     1               ; the music is a PCjr resource
        IFDEF   SCUMM_V3
m_adlib         RMB     1               ; ... the v3 game's AdLib track
m_mt32          RMB     1               ; ... its Roland MT-32 track
        ENDC

        ENDSECTION

        SECTION bss
; read by the FIRQ handler (sound_firq.asm): always mapped
_sound_state    RMB     1
rd_s            RMB     1
wr_s            RMB     1
        IFNE    DAC_SOUND
ring            RMB     256
        ELSE
ring            RMB     1               ; (only the DAC's effects use it)
        ENDC
q_rd            RMB     1
q_wr            RMB     1
ssc_ok          RMB     1
timer_on        RMB     1
_ssc_sel        RMB     1               ; $FF7F for the cartridge (sound.c)
        ENDSECTION

