; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; sound: music and PCjr effects on a cartridge: the
; Speech/Sound Cartridge's AY-3-8913, the SuperSprite FM+'s YM2413 and the
; others below. (The CoCo's own DAC plays nothing.)
;
; The 60 Hz IRQ calls sound_refill, which runs the music stream for this tick
; (tools/coco3/aymusic.py describes it) and a PCjr effect. The Speech/Sound
; Cartridge's bytes go through a queue: the GIME timer raises FIRQ, and the
; handler (sound_firq.asm) feeds the cartridge one byte at a time, once it has
; reported ready ($FF7E bit 7) for SSC_SETTLE interrupts in a row, so the CPU
; never waits on it. The timer runs only while a byte is waiting. The
; SuperSprite's YM2413 needs no queue: the 60 Hz tick writes it directly
; ($FF76 register, $FF77 value) with the short pauses the chip needs after
; each write.
;
; The CoCo's sound switch passes one source to the speaker: the cartridge
; while music or an effect plays, else the DAC, which holds still and so is
; silent (sound_mux, which the joystick routine restores after a read).
;
; C interface (see sound.h):
;   void sound_refill(void);         from the 60 Hz interrupt
;   void music_hw_start(uint8_t bank_block, uint8_t stream_hi, uint16_t stream_lo);
;   void music_hw_stop(void);
;   extern uint8_t sound_music_on;   1 while a music stream runs
;   extern uint8_t sound_music_dev;  where music goes: 1 Speech/Sound
;                                    Cartridge, 2 SuperSprite FM+ (only
;                                    when built with SUPERSPRITE_VM=1), 3 xSID
;                                    (XSID=1: a SID at XSID_BASE); set by
;                                    sound.c before music_hw_start)
;   extern uint8_t sound_mux;        0 DAC (silent) to the speaker, 1 cartridge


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
MMU_SLOT6       EQU     $FFA6
VEC_FIRQ        EQU     $FEF4
TIMER_COUNT     EQU     598             ; 3,579,545 Hz / ~600 = 5,966 Hz
FIRQ_TIMER      EQU     $20
QMASK           EQU     $3F             ; cartridge queue: 64 bytes
MUS_WIN         EQU     $C000           ; slot 6 while reading music
MUS_END         EQU     $FF
MUS_WAIT        EQU     $80

        SECTION code

_sound_refill           EXPORT
        IMPORT  _sound_firq             ; sound_firq.asm (always mapped)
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
        IFNDEF  SCUMM_V3                ; (the streams: the v2 games')
_music_hw_start         EXPORT
        ENDC
_music_hw_stop          EXPORT
        IFNDEF  PCJR_MUSIC
PCJR_MUSIC      EQU     1               ; the DOS version's PCjr music (pcjr_player.asm)
        ENDC
        IFNE    PCJR_MUSIC
        IFNDEF  SCUMM_V3
_pcjr_hw_start          EXPORT
        ENDC
_pcjr_fx_start          EXPORT
_pcjr_fx_stop           EXPORT
_pcjr_fx_on             EXPORT
; The PCjr player is an overlay (ovl_pcjr.asm); in the v3 and v4 games the
; AdLib effect player takes the same block, when there's FM.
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
_adlib_native_start     EXPORT
_mt32_hw_start          EXPORT
        IFDEF   MT32_MARKS
        IMPORT  _sound_marks
        ENDC
_midi_detect            EXPORT
_v3_probe               EXPORT
        IFDEF   MT32_PASS
_mt32_resume            EXPORT
        ENDC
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
BLANK_60        EQU     62-ARM_LATE     ; lines from vsync to row 0, less the
ARM_LATE        EQU     10               ;  lines until the sound tick arms it (4 to 7), and the timer's own 1 or 2
BLANK_50        EQU     112-ARM_LATE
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

; timer_maybe_stop: FIRQs run only while bytes wait for
; the cartridge (or the MT-32): start them if bytes wait, stop them if not.
; (The FIRQ handler stops itself when it sends the last one.) Interrupts
; masked.
timer_maybe_stop
        IFDEF   SPLIT_SCROLL
        LDA     split_phase
        BNE     tm_out
        ENDC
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
        LDB     #BLANK_60
        TST     _video_50hz
        BEQ     sa_top
        LDB     #BLANK_50
sa_top  CLRA
        ADDB    _split_row0
        ADCA    #0
        STB     GIME_TIMER_LO
        STA     GIME_TIMER_HI
        LDA     GIME_FIRQENR            ; drop anything pending, and enable last:
        LDA     #$20                    ;  while the timer is 0 (no sound), just
        STA     GIME_FIRQENR            ;  enabling its interrupt fires it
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
        LDA     PIA1_CB                 ; and sound output on: a chip written
        ORA     #$08                    ;  at once (GMC, FM) starts no timer,
        STA     PIA1_CB                 ;  so nothing else turns it on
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
        LBSR    music_tick
        IFNE    PCJR_MUSIC
        LBSR    pcjr_fx_tick            ; a PCjr effect
        ENDC
        PSHS    CC
        ORCC    #$50
        LBSR    timer_maybe_stop
        PULS    CC
        PULS    Y,U,PC


        IFNDEF  SCUMM_V3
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
        LBSR    mux_cart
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
        LBSR    mux_cart
        TST     _pj_dev                 ; the AY: through the queue, fed by FIRQ
        BNE     pj_out                  ; (the GMC is written at once)
        LBSR    timer_start
pj_out
        ANDCC   #$AF
        PULS    Y,U,PC
        ENDC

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
        CLR     m_adlib                 ; one of the two drivers, whichever is
        CLR     m_mt32                  ;  loaded: every note off (the FM's
        LBSR    midi_silence            ;  effects keep their voices)
        LDD     _sfx_shared             ; the cartridge is heard while they play
        BNE     mo_out
        ELSE
        IFNE    PCJR_MUSIC
        IFNDEF  SCUMM_V3
        TST     m_pcjr
        BEQ     mo_npj
        CLR     m_pcjr
        TST     _pj_dev
        BEQ     mo_npj
        LBSR    pcjr_silence            ; the GMC: its voices off
        BRA     mo_mux
mo_npj
        ENDC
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
        ENDC
mo_mux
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

        IFNDEF  SCUMM_V3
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

        ENDC

; ---- music_tick: one tick of the stream ---------------------------------------
music_tick
        LDA     _sound_music_on
        BEQ     mt_rts
        IFDEF   SCUMM_V3
        LBSR    v3_music_tick
mt_rts  RTS
        ELSE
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

        ENDC

        IFDEF   SCUMM_V3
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
        LBSR    mux_cart
        ANDCC   #$AF
        LDB     #1
        PULS    Y,U,PC
an_no   ANDCC   #$AF
        CLRB
        PULS    Y,U,PC

; mt32_hw_start(bank_block, res_hi, res_lo): a Roland track (rolandsound.py's
; form, ending 00) for the MT-32. Stack after PSHS Y,U: 0-3 Y,U, 4-5 return,
; 7 bank_block, 9 res_hi, 10-11 res_lo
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
        IFDEF   MT32_MARKS
        LDX     #0
        STX     _sound_marks
        ENDC
        LDA     #1
        STA     m_mt32
        STA     _sound_music_on
        LBSR    timer_start             ; the FIRQ sends the MIDI bytes
        ANDCC   #$AF
        PULS    Y,U,PC
        IFDEF   MT32_PASS
; mt32_resume(): the track goes on from where music_off left it
_mt32_resume
        ORCC    #$50
        LDA     #1
        STA     m_mt32
        STA     _sound_music_on
        BSR     midi_resume
        LBSR    timer_start
        ANDCC   #$AF
        RTS
midi_resume
        PSHS    X
        LDX     #OVL_AT+19
        BRA     ovl_go
        ENDC

; ---- the driver overlay (ovl_adlib.asm / ovl_mt32.asm) ----------------------
; Loaded at $9000 with block $3E in slot 4 (past the v3 object table; Monkey
; Island: $8600 and $2B, memmap.h):
; each stub maps it there, calls its table, and puts slot 4 back; A, B, X,
; Y go in, A and CC come back.
        IFDEF   SCUMM_V4
OVL_BLK         EQU     $2B
OVL_AT          EQU     $8600
        ELSE
OVL_BLK         EQU     $3E
OVL_AT          EQU     $9000
        ENDC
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
; v3_probe(struct sound_found *): with the MT-32's overlay in (ovl_mt32.asm)
_v3_probe
        PSHS    X,Y,U
        LDX     8,S
        BSR     adlib_native
        PULS    X,Y,U,PC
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
        IFDEF   FX_DRV_BLK
SFX_BLK         EQU     FX_DRV_BLK      ; memmap.h: BLK_SFX_DRV
        ELSE
SFX_BLK         EQU     $34             ; memmap.h: BLK_SFX_DRV
        ENDC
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
        PSHS    B
        LBSR    mux_cart
        PULS    B
sc_out  PULS    A
        STA     MMU_SLOT4
        PULS    CC,PC
_sfx_shared     RMB     4               ; the voices effects have (sfx_ovl.c)
        ENDC

; v3_music_tick: the AdLib or MT-32 player's tick (the music turned off when
; it ends)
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
vt_yes
vt_no   RTS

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
        IFDEF   FX_DRV_BLK
PJ_BLK          EQU     FX_DRV_BLK      ; memmap.h: BLK_PCJR_DRV
        ELSE
PJ_BLK          EQU     $34             ; memmap.h: BLK_PCJR_DRV
        ENDC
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
; An effect as the DOS version's PCjr resource (sound.c has decided it may
; take the chip: pj_dev set). It plays
; beside music on another device; music on the same chip was stopped.
; Stack as music_hw_start's.
_pcjr_fx_start
        PSHS    Y,U
        ORCC    #$50
        IFNDEF  SCUMM_V3
        TST     m_pcjr                  ; (the player was the music's: it's stopped)
        BEQ     pf_go
        LBSR    music_off
        ENDC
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

; the player's other state, also only used here and by sound.c
        IFEQ    SSC_AY
q               RMB     QMASK+1         ; (no cartridge: never read)
        ENDC
bank_blk        RMB     1
_sound_music_dev RMB    1
        IFNDEF  SCUMM_V3
m_flags         RMB     1
m_wait          RMB     1
m_blk           RMB     1
m_off           RMB     2
m_lblk          RMB     1
m_loff          RMB     2
m_pcjr          RMB     1               ; the music is a PCjr resource
        ENDC
        IFDEF   SCUMM_V3
m_adlib         RMB     1               ; ... the v3 game's AdLib track
m_mt32          RMB     1               ; ... its Roland MT-32 track
        ENDC

        ENDSECTION

        SECTION bss
; read by the FIRQ handler (sound_firq.asm): always mapped
q_rd            RMB     1
q_wr            RMB     1
ssc_ok          RMB     1
timer_on        RMB     1
_ssc_sel        RMB     1               ; $FF7F for the cartridge (sound.c)
        ENDSECTION

