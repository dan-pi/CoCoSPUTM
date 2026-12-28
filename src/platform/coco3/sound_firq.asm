; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; the sound FIRQ handler (see sound_asm.asm)
;
; Per GIME timer interrupt: one queued byte to the Speech/Sound Cartridge
; when it has been ready long enough; in the v3 builds, one queued MIDI byte
; to the MIDI Maestro when its ACIA is ready. In its own file so that, in the
; engine, it sits in always-mapped memory while the rest of the player is in a
; code bank.


SSC_PORT        EQU     $FF7E
SSC_SETTLE      EQU     2               ; ready this many interrupts before a byte
GIME_FIRQENR    EQU     $FF93
GIME_TIMER_HI   EQU     $FF94
GIME_TIMER_LO   EQU     $FF95
QMASK           EQU     $3F             ; cartridge queue: 64 bytes
ACIA_ST         EQU     $FF6E           ; the MIDI Maestro (SCUMM_V3: MT-32 music)
ACIA_DATA       EQU     $FF6F
MQMASK          EQU     $3F             ; its queue: 64 bytes

        SECTION code

        IFDEF   SPLIT_SCROLL
; Split scrolling: the picture (_split_rows rows from _split_row0; v3 games
; move it) is shown from its own horizontal offset, the text above and below from 0. The timer counts scanlines from
; the vsync to the picture's top, then to its bottom; the rest of the frame
; is the sound's.
GIME_INIT1      EQU     $FF91
GIME_HOFF       EQU     $FF9F
        IFDEF   HIRES_MOUSE
        IMPORT  _hires_sample
        IFDEF   GAME_LOOM
        IMPORT  _hires_want
        IMPORT  _hires_count
        ELSE
hires_count_up  EXPORT
        IFDEF   MT32_PASS
        IMPORT  _hires_want
        IMPORT  _hires_count
        ELSE
_hires          EXPORT
_hires_want     EXPORT
_hires_count    EXPORT
        ENDC
        ENDC
PIA0_DA         EQU     $FF00
PIA0_CA         EQU     $FF01
PIA0_CB         EQU     $FF03
DAC             EQU     $FF20
PIA1_CB         EQU     $FF23
HS_X            EQU     $FF11
        ENDC
_split_hoff     EXPORT
split_phase     EXPORT
_split_row0     EXPORT
_split_rows     EXPORT
_split_due      EXPORT

        ENDC

_sound_firq     EXPORT
_sound_music_on         EXPORT
        IFDEF   MT32_MARKS
_sound_marks            EXPORT
        ENDC
        IFDEF   SCUMM_V3
q_head          EXPORT                  ; the MIDI queue (mt32_player.asm's)
q_tail          EXPORT
queue           EXPORT
        ENDC
        IMPORT  q_rd
        IMPORT  _ssc_sel
        IMPORT  q_wr
        IMPORT  ssc_ok
        IMPORT  timer_on

MPAK_SEL        EQU     $FF7F

; ---- FIRQ -------------------------------------------------------------------
        IFDEF   HIRES_MOUSE
        IFNDEF  GAME_LOOM               ; (where there is room for it)
hires_count_up
        INCLUDE "hires_count.inc"
        IFNDEF  MT32_PASS
_hires          FDB     160,480,0,160,480,0   ; (data, here: input_hires.c)
_hires_count    FDB     0
_hires_want     FCB     0
        ENDC
        ENDC
        ENDC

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
        LDB     _split_rows             ; (it starts a line or two early: the text
        INCB                            ;  above has nothing there, the picture has)
        INCB
        CLRA
        STB     GIME_TIMER_LO           ; low first: the high byte's write
        STA     GIME_TIMER_HI           ;  starts the count
        INC     split_phase
        IFDEF   HIRES_MOUSE
        CMPB    #125                    ; (rows, and 2: it takes 7.5 ms, or 118 rows)
        BLO     firq_top
        LDA     _hires_want             ; the mouse, while the picture is drawn
        BEQ     firq_top
        LBSR    _hires_sample
        ENDC
firq_top
        LBRA     firq_rti
firq_bottom
        LDA     #$80                    ; the picture's bottom
        STA     GIME_HOFF
        CLR     split_phase
        LDA     #$20                    ; TINS = 279 ns clock again
        STA     GIME_INIT1
        LDD     #598                    ; the sound rate, if anything waits
        STA     GIME_TIMER_HI           ;  (else the timer stops below)
        STB     GIME_TIMER_LO
        BRA     firq_idle
firq_sound
        ENDC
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
        LDA     q_rd                    ; nothing waiting: stop the timer (the
                                        ; 60 Hz tick starts it when it queues more)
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
        IFDEF   Q_IN_DATA
        ENDSECTION
        SECTION bss
q               RMB     QMASK+1         ; the cartridge queue
        ENDSECTION
        SECTION code
        ELSE
q               RMB     QMASK+1         ; the cartridge queue (in the code: the data is full)
        ENDC
ssc_back        RMB     1
        ENDC

        IFDEF   SCUMM_V3
q_head  RMB     1                       ; (mt32_player.asm fills it)
q_tail  RMB     1
queue   RMB     MQMASK+1
        ENDC

        IFDEF   SPLIT_SCROLL
_split_due      FCB     0               ; a vsync: arm (sound_asm.asm)
_split_hoff     FCB     $80             ; the shown screen's offset ($FF9F)
split_phase     FCB     0               ; 1: to the picture, 2: in it
_split_row0     FCB     16              ; the picture's first screen row
_split_rows     FCB     128             ;  and how many
        ENDC
        IFDEF   MT32_MARKS
_sound_marks    FDB     0               ; markers the MT-32's tune has passed
        ENDC
_sound_music_on FCB     0               ; here: code in several banks reads it

        ENDSECTION
