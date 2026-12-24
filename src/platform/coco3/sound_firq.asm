; SPUTM-CoCo - the sound FIRQ handler (see sound_asm.asm)
;
; One sample per GIME timer interrupt: the next byte of the effect ring to
; the DAC, and one queued byte to the Speech/Sound Cartridge when it has
; been ready long enough; in the v3 builds, one queued MIDI byte to the
; MIDI Maestro when its ACIA is ready. In its own file so that, in the engine, it sits
; in always-mapped memory while the rest of the player is in a code bank.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

DAC             EQU     $FF20
SSC_PORT        EQU     $FF7E
SSC_SETTLE      EQU     2               ; ready this many interrupts before a byte
GIME_FIRQENR    EQU     $FF93
GIME_TIMER_HI   EQU     $FF94
GIME_TIMER_LO   EQU     $FF95
SILENCE         EQU     $82
QMASK           EQU     $3F             ; cartridge queue: 64 bytes
ACIA_ST         EQU     $FF6E           ; the MIDI Maestro (SCUMM_V3: MT-32 music)
ACIA_DATA       EQU     $FF6F
MQMASK          EQU     $3F             ; its queue: 64 bytes

        SECTION code

        IFDEF   SPLIT_SCROLL
; Split scrolling: the picture (rows 16-143) is shown from its own horizontal
; offset, the text above and below from 0. The timer counts scanlines from
; the vsync to the picture's top, then to its bottom; the rest of the frame
; is the sound's.
GIME_INIT0      EQU     $FF90
GIME_INIT1      EQU     $FF91
GIME_HOFF       EQU     $FF9F
VEC_FIRQ        EQU     $FEF4
TOP_60          EQU     62+16-1         ; lines from vsync to row 16, less one
TOP_50          EQU     112+16-1
PIC_LINES       EQU     128-1
_split_arm      EXPORT
_split_hoff     EXPORT
split_phase     EXPORT
        IMPORT  _gime_init0
        IMPORT  _video_50hz

; void split_arm(void): at each vsync, after any flip.
_split_arm
        PSHS    CC
        ORCC    #$50
        LDA     #$80
        STA     GIME_HOFF               ; the top text rows
        CMPA    _split_hoff
        BNE     sa_on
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
        LDB     #TOP_60
        TST     _video_50hz
        BEQ     sa_top
        LDB     #TOP_50
sa_top  CLRA
        STA     GIME_TIMER_HI
        STB     GIME_TIMER_LO
sa_out  PULS    CC,PC
        ENDC

_sound_firq             EXPORT
_sound_music_on         EXPORT
        IFDEF   SCUMM_V3
q_head          EXPORT                  ; the MIDI queue (mt32_player.asm's)
q_tail          EXPORT
queue           EXPORT
        ENDC
        IMPORT  _sound_state
        IMPORT  rd_s
        IMPORT  wr_s
        IMPORT  ring
        IMPORT  q_rd
        IMPORT  _ssc_sel
        IMPORT  q_wr
        IMPORT  ssc_ok
        IMPORT  timer_on

MPAK_SEL        EQU     $FF7F

; ---- FIRQ: one sample -------------------------------------------------------
_sound_firq
        PSHS    A,B,X
        LDB     GIME_FIRQENR            ; acknowledge
        IFDEF   SPLIT_SCROLL
        LDA     split_phase
        BEQ     firq_sound
        DECA
        BNE     firq_bottom
        LDA     _split_hoff             ; the picture's top
        STA     GIME_HOFF
        LDD     #PIC_LINES
        STA     GIME_TIMER_HI
        STB     GIME_TIMER_LO
        INC     split_phase
        LBRA     firq_rti
firq_bottom
        LDA     #$80                    ; the picture's bottom
        STA     GIME_HOFF
        CLR     split_phase
        LDA     #$20                    ; TINS = 279 ns clock again
        STA     GIME_INIT1
        LDD     #598                    ; the sample rate, if anything waits
        STA     GIME_TIMER_HI           ;  (else the timer stops below)
        STB     GIME_TIMER_LO
        BRA     firq_idle
firq_sound
        ENDC
        LDA     _sound_state
        BEQ     firq_ssc                ; no effect: leave the DAC alone
        LDB     rd_s
        CMPB    wr_s
        BEQ     firq_empty              ; nothing queued: hold silence
        LDX     #ring+128
        LDB     B,X
        STB     DAC
        INC     rd_s
        BRA     firq_ssc
firq_empty
        LDB     #SILENCE
        STB     DAC
firq_ssc
        IFNE    SSC_AY
        LDA     q_rd                    ; anything for the cartridge?
        CMPA    q_wr
        BEQ     firq_out
        LDB     MPAK_SEL
        STB     ssc_back
        LDB     _ssc_sel
        STB     MPAK_SEL                ; the cartridge's slot
        LDB     SSC_PORT
        BPL     firq_busy               ; bit 7 clear: still busy
        INC     ssc_ok
        LDB     ssc_ok
        CMPB    #SSC_SETTLE
        BLO     firq_back
        LDX     #q
        LDB     A,X
        STB     SSC_PORT
        INCA
        ANDA    #QMASK
        STA     q_rd
firq_busy
        CLR     ssc_ok
firq_back
        LDB     ssc_back
        STB     MPAK_SEL
        ENDC
firq_out
        IFDEF   SCUMM_V3
        LDB     q_tail                  ; a MIDI byte for the MT-32, when the
        CMPB    q_head                  ;  MIDI Maestro's ACIA takes one
        BEQ     firq_done
        LDA     ACIA_ST
        BITA    #2
        BEQ     firq_done
        LDX     #queue
        LDA     B,X
        STA     ACIA_DATA
        INCB
        ANDB    #MQMASK
        STB     q_tail
firq_done
        ENDC
firq_idle
        LDA     _sound_state            ; nothing playing and nothing waiting:
        BNE     firq_rti                ; stop the timer (the 60 Hz tick
        LDA     q_rd                    ; starts it when it queues more)
        CMPA    q_wr
        BNE     firq_rti
        IFDEF   SCUMM_V3
        LDA     q_head
        CMPA    q_tail
        BNE     firq_rti
        ENDC
        CLR     GIME_FIRQENR
        CLR     GIME_TIMER_HI
        CLR     GIME_TIMER_LO
        CLR     timer_on
firq_rti
        PULS    A,B,X
        RTI
        IFNE    SSC_AY
q               EXPORT
q               RMB     QMASK+1         ; the cartridge queue (in the code: the data is full)
ssc_back        RMB     1
        ENDC

        IFDEF   SCUMM_V3
q_head  RMB     1                       ; (mt32_player.asm fills it)
q_tail  RMB     1
queue   RMB     MQMASK+1
        ENDC

        IFDEF   SPLIT_SCROLL
_split_hoff     FCB     $80             ; the shown screen's offset ($FF9F)
split_phase     FCB     0               ; 1: to the picture, 2: in it
        ENDC
_sound_music_on FCB     0               ; here: code in several banks reads it

        ENDSECTION
