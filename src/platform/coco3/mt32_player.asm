; SPUTM-CoCo - Loom's Roland MT-32 music, out of a MIDI cartridge
;
; The track is the Roland upgrade's resource as it is (rolandsound.py: one
; byte in front, 1 if it loops), played as ScummVM's MidiParser_RO reads it:
;   F0 n / F1 n   a delay of n / 256 + n ticks (4 every 1/60 s)
;   Ax            a marker;  8x 9x Bx Ex  two data bytes;  Cx Dx  one
;   (a data byte where a status should be: the last status again)
;   FF            the end: it loops;  00 or F0 00 (or the track's end) the end
; The MT-32 is reset at the start (its factory setup: parts 1-8 on MIDI
; channels 2-9, rhythm on 10). Indy 3's tracks and one of Loom's also use
; channel 1: at its first event there part 8 moves from channel 9 to it, and
; if channel 9 turns up after all (Loom) part 8 goes back and part 4
; (channel 5, a few notes) goes instead. Each new track starts from factory.
; Each event goes out as it is, with running status, through a 256-byte
; queue: midi_drain sends what the MIDI Maestro's 6850 ACIA ($FF6E status
; and control, $FF6F data; 500 kHz, /16: 31250 baud) will take, so a busy
; frame's bytes follow over the next. rolandsound.py's Player is the
; reference, byte for byte.
;
; The track is reached through slots 5 and 6 ($A000-$DFFF), borrowed for
; the tick and put back; the window moves on a block when the read point
; passes $C000.
; Calls (IRQ masked): midi_init, midi_begin (A = first block, X = offset,
; Y = the track's length), midi_tick (Z set when over), midi_drain,
; midi_silence (every channel's notes off, sent).
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

MMU_SLOT5       EQU     $FFA5
MMU_SLOT6       EQU     $FFA6
WIN             EQU     $A000
WIN_END         EQU     $C000
ACIA_ST         EQU     $FF6E
ACIA_DATA       EQU     $FF6F
TPF             EQU     4               ; ticks a frame
        IFDEF   MIDI_FIRQ_QUEUE
QMASK           EQU     $3F             ; (the engine: 64 bytes in sound_firq.asm,
        ELSE                            ;  sent by its FIRQ as the ACIA takes them)
QMASK           EQU     $FF
        ENDC

        SECTION code

midi_init       EXPORT
midi_begin      EXPORT
midi_tick       EXPORT
midi_drain      EXPORT
midi_silence    EXPORT
        IFDEF   MIDI_FIRQ_QUEUE
        IFDEF   DRV_OVERLAY
        INCLUDE "syms.inc"              ; (the engine's, from its map: an overlay)
q_head          EQU     q_head_AT
q_tail          EQU     q_tail_AT
queue           EQU     queue_AT
        ELSE
q_head          IMPORT
q_tail          IMPORT
queue           IMPORT
        ENDC
        ENDC

; ---- the ACIA ------------------------------------------------------------------
midi_init
        LDA     #$03                    ; master reset
        STA     ACIA_ST
        LDA     #$15                    ; /16, 8 bits, 1 stop, no interrupts
        STA     ACIA_ST
        CLR     q_head
        CLR     q_tail
        LDA     #$FF
        STA     o_run
        LDA     #1
        STA     m_done
        CLR     m_map
        PSHS    X,Y
        LDY     #sx_reset
        LBSR    sysex
mi_dr   LBSR    midi_drain
        LDB     q_tail
        CMPB    q_head
        BNE     mi_dr
        LDX     #$C000                  ; an early MT-32 drops what follows a
mi_wt   LEAX    -1,X                    ; reset too soon (about 0.25 s)
        BNE     mi_wt
        IFDEF   MT32_IMUSE
        LBSR    imuse_init
        ENDC
        IFDEF   MT32_PASS
; The Passport sampler (passroland.py): the instruments its Indy 3 tunes use as
; iMUSE sets up all 128 (below); its other tunes use none of these, and play on
; the factory's, as LucasArts' drivers have them.
        LDX     #pass_patches
mp_lp   LDB     ,X+
        BMI     mp_done
        LDA     #8
        MUL
        ORB     #4                      ; D = the patch's bend range, 7 bits a byte
        ASLB
        ROLA
        LSRB
        STD     sx_patch+6
        PSHS    B
        ADDA    ,S+
        ADDA    #$15
        NEGA
        ANDA    #$7F
        STA     sx_patch+11
        LDY     #sx_patch
        LBSR    sysex
        PSHS    X
mp_dr   LBSR    midi_drain
        LDB     q_tail
        CMPB    q_head
        BNE     mp_dr
        LDX     #$0460                  ; (5 ms)
mp_wt   LEAX    -1,X
        BNE     mp_wt
        PULS    X
        BRA     mp_lp
mp_done LDY     #sx_patch89
        LBSR    sysex
        ENDC
        PULS    X,Y,PC

        IFDEF   MT32_PASS
pass_patches    FCB     49,50,51,56,72,88,92,$FF
; one of Monkey Island's tunes plays instrument 90 too, as the factory has it:
; Indy 3's (passroland.py) is this copy of it, as 89, which nothing else uses
sx_patch89      FCB     $F0,$41,$10,$16,$12,$05,$05,$48,1,26,24,50,16,0,0,0,$39,$F7
sx_patch        FCB     $F0,$41,$10,$16,$12,$05,0,0,$10,0,0,0,$F7
        ENDC

        IFDEF   MT32_IMUSE
; Indy 3's tracks (Darasco's) are iMUSE's, whose driver sets the MT-32 up after
; the reset (ScummVM's IMuseDriver_MT32::initDevice). LucasArts' own drivers of
; 1990, for Loom and Monkey Island, send no SysEx: those play on the reset alone.
imuse_init
        LDY     #sx_system              ; tuning, reverb, voices kept for each part
        LBSR    sysex
        LDX     #$2300                  ; (40 ms)
        BSR     ii_wait
        LDY     #sx_drums               ; drums on notes 24-34
        LBSR    sysex
        LDX     #$2300
        BSR     ii_wait
        LDD     #4                      ; each patch: bends of 16 semitones, and
ii_pat  STD     m_rem                   ;  no reverb, as all the tracks' parts ask
        ANDB    #$7F
        STB     sx_patch+7
        LDD     m_rem
        ASLB
        ROLA                            ; (its address, 7 bits a byte)
        STA     sx_patch+6
        ADDA    sx_patch+7
        ADDA    #$15
        NEGA
        ANDA    #$7F
        STA     sx_patch+11
        LDY     #sx_patch
        LBSR    sysex
        LDX     #$0460                  ; (5 ms)
        BSR     ii_wait
        LDD     m_rem
        ADDD    #8
        CMPD    #128*8
        BLO     ii_pat
        CLRA                            ; and each channel
ii_chan PSHS    A
        LDY     #ii_ctl
ii_byte LDB     ,Y+
        BEQ     ii_next
        ORB     ,S                      ; a status
        LBSR    put
        LDB     ,Y+
        LBSR    put
        CMPY    #ii_ctl+2
        BEQ     ii_byte                 ; (the first has one data byte)
        LDB     ,Y+
        LBSR    put
        BRA     ii_byte
ii_next PULS    A
        INCA
        CMPA    #16
        BNE     ii_chan
        LDB     #$FF
        STB     o_run
        LDX     #1
ii_wait LBSR    midi_drain              ; all of it out, then X * 8 cycles
        LDB     q_tail
        CMPB    q_head
        BNE     ii_wait
ii_lp   LEAX    -1,X
        BNE     ii_lp
        RTS
; program 0; the pedal up, notes off, the middle, no bend
ii_ctl          FCB     $C0,0,$B0,$40,0,$B0,$7B,0,$B0,$0A,$3F,$E0,0,$40,0
sx_system       FCB     $F0,$41,$10,$16,$12,$10,$00,$00,$40,$00,$04
                FCB     $04,$04,$04,$04,$04,$04,$04,$04,$04,$00,$01
                FCB     $02,$03,$04,$05,$06,$07,$08,$09,$64,$77,$F7
sx_drums        FCB     $F0,$41,$10,$16,$12,$03,$01,$10,$40,$64,$07
                FCB     $00,$4A,$64,$06,$00,$41,$64,$07,$00,$4B,$64
                FCB     $08,$00,$45,$64,$06,$00,$44,$64,$0B,$00,$51
                FCB     $64,$05,$00,$43,$64,$08,$00,$50,$64,$07,$00
                FCB     $42,$64,$03,$00,$4C,$64,$07,$00,$44,$F7
sx_patch        FCB     $F0,$41,$10,$16,$12,$05,0,0,$10,0,0,0,$F7
        ENDC

; sysex: the message at Y (to its F7) queued; running status ends with it
; (X is the track's read point)
sysex   LDB     ,Y+
        LBSR    put
        CMPB    #$F7
        BNE     sysex
        LDB     #$FF
        STB     o_run
        RTS

; Roland DT1: F0 41, device 17, MT-32, 12, address, data, checksum, F7.
; 10 00 0D+part is the part's MIDI channel (0 = channel 1)
sx_reset        FCB     $F0,$41,$10,$16,$12,$7F,$00,$00,$00,$01,$F7
sx_p8_ch1       FCB     $F0,$41,$10,$16,$12,$10,$00,$14,$00,$5C,$F7
sx_p8_back      FCB     $F0,$41,$10,$16,$12,$10,$00,$14,$08,$54,$F7
sx_p4_ch1       FCB     $F0,$41,$10,$16,$12,$10,$00,$10,$00,$60,$F7
sx_p4_back      FCB     $F0,$41,$10,$16,$12,$10,$00,$10,$04,$5C,$F7

; midi_drain: as many queued bytes out as the ACIA takes now
midi_drain
        PSHS    CC,A,B,X
        IFDEF   MIDI_FIRQ_QUEUE
        ORCC    #$40                    ; (the FIRQ drains it too: not both at once)
        ENDC
md_lp   LDB     q_tail
        CMPB    q_head
        BEQ     md_out
        LDA     ACIA_ST
        BITA    #2                      ; transmit register empty?
        BEQ     md_out
        LDX     #queue
        ABX                             ; (B unsigned: B,X would reach below)
        LDA     ,X
        STA     ACIA_DATA
        INCB
        ANDB    #QMASK
        STB     q_tail
        BRA     md_lp
md_out  PULS    CC,A,B,X,PC

; put: B into the queue (a full queue is sent from first)
put     PSHS    A,B,X
pu_full LDA     q_head
        INCA
        ANDA    #QMASK
        CMPA    q_tail
        BNE     pu_ok
        BSR     midi_drain
        BRA     pu_full
pu_ok   LDX     #queue
        LDB     q_head
        ABX
        LDB     1,S
        STB     ,X
        LDA     q_head
        INCA
        ANDA    #QMASK
        STA     q_head
        PULS    A,B,X,PC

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
        LDA     m_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        RTS

map_out LDA     sv5
        STA     MMU_SLOT5
        LDA     sv6
        STA     MMU_SLOT6
        RTS

; rd: B = the next track byte (Z set past its end); X moves on, the window
; with it
rd      LDD     m_left
        BEQ     rd_end
        SUBD    #1
        STD     m_left
        CMPX    #WIN_END
        BLO     rd_get
        LEAX    -$2000,X
        INC     m_blk
        LDA     m_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
rd_get  LDB     ,X+
        ANDCC   #$FB
        RTS
rd_end  CLRB                            ; (as 00: the end)
        ORCC    #$04
        RTS

; ---- midi_begin: A = block, X = offset, Y = length (the loop byte first) ----
midi_begin
        PSHS    X,Y,U
        STA     m_blk
        STY     m_left
        TFR     X,D
        ANDA    #$1F
        ADDD    #WIN
        TFR     D,X
        LBSR    map_in
        LBSR    rd                      ; the loop byte
        STX     m_base
        STX     m_x
        LDD     m_left
        STD     m_bleft
        LDA     m_blk
        STA     m_bblk
        LDD     #0
        STD     m_rem
        CLR     m_done
        LDA     #$90
        STA     i_run
        LDA     #$FF
        STA     o_run
        LDX     #m_chans
        LDB     #16
mb_cl   CLR     ,X+
        DECB
        BNE     mb_cl
        LDA     m_map                   ; the last track's channels undone
        BEQ     mb_map
        LDY     #sx_p8_back
        DECA
        BEQ     mb_sx
        LDY     #sx_p4_back
mb_sx   LBSR    sysex
        CLR     m_map
mb_map  LBSR    map_out
        PULS    X,Y,U,PC

; ---- midi_tick: one frame; Z set when the music is over ---------------------
midi_tick
        PSHS    X,Y,U
        TST     m_done
        LBNE    mt_over
        LBSR    map_in
        LDX     m_x
        LDD     m_rem
        SUBD    #TPF
        STD     m_rem
mt_lp   LDD     m_rem                   ; rem <= 0: an event is due
        BGT     mt_out
        LBSR    rd
        TSTB                            ; 00 (or past the end): over
        BEQ     mt_end
        CMPB    #$F0
        BEQ     mt_dl
        CMPB    #$F1
        BEQ     mt_dl
        CMPB    #$FF
        BEQ     mt_loop
        TFR     B,A
        ANDA    #$F0
        CMPA    #$A0
        IFDEF   MT32_MARKS
        BNE     mt_ev
        INC     _sound_marks_AT+1       ; a marker: the scripts' music timer
        BNE     mt_lp
        INC     _sound_marks_AT
        BRA     mt_lp
mt_ev
        ELSE
        BEQ     mt_lp                   ; a marker
        ENDC
        TSTB
        BMI     mt_st
        LEAX    -1,X                    ; a data byte: the last status again
        LDD     m_left
        ADDD    #1
        STD     m_left
        LDB     i_run
mt_st   STB     i_run
        LBSR    event
        BRA     mt_lp
mt_dl   PSHS    B                       ; F0 n / F1 n: n / 256 + n more
        LBSR    rd
        PULS    A
        SUBA    #$F0
        CMPD    #0                      ; (none: LucasArts' driver ends there)
        BEQ     mt_end
        ADDD    m_rem
        STD     m_rem
        BRA     mt_lp
mt_loop LBSR    notes_off               ; FF: again from the start
        LDA     m_bblk
        STA     m_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        LDX     m_base
        LDD     m_bleft
        STD     m_left
        BRA     mt_lp
mt_end  LBSR    notes_off               ; 00: over
        LDA     #1
        STA     m_done
mt_out  STX     m_x
        LBSR    map_out
mt_over LDA     m_done
        PULS    X,Y,U
        TSTA
        BEQ     mt_nz
        CLRA
        RTS
mt_nz   LDA     #1
        RTS

; event: status B (i_run) and its data bytes from the track, queued
event   STB     t_st
        ANDB    #$0F
        BEQ     ev_ch1
        CMPB    #8
        BNE     ev_use
        LDA     m_map                   ; channel 9, and part 8 is on 1:
        DECA
        BNE     ev_use
        CLRB                            ; give it back, part 4 instead
        BSR     ch_off
        LDY     #sx_p8_back
        LBSR    sysex
        LDB     #4
        BSR     ch_off
        LDY     #sx_p4_ch1
        LBSR    sysex
        LDA     #2
        BRA     ev_map
ev_ch1  TST     m_map
        BNE     ev_use
        LDB     #8
        BSR     ch_off
        LDY     #sx_p8_ch1
        LBSR    sysex
        LDA     #1
ev_map  STA     m_map
        LDB     t_st
        ANDB    #$0F
ev_use                                  ; this channel has been used
        LDY     #m_chans
        LDA     #1
        STA     B,Y
        LDB     t_st
        CMPB    o_run                   ; running status out
        BEQ     ev_d
        STB     o_run
        LBSR    put
ev_d    LDA     t_st
        ANDA    #$F0
        CMPA    #$C0
        BEQ     ev_1
        CMPA    #$D0
        BEQ     ev_1
        LBSR    rd
        LBSR    put
ev_1    LBSR    rd
        LBRA    put

; ch_off: all notes off on channel B (before its part moves)
ch_off  ORB     #$B0
        CMPB    o_run
        BEQ     co_d
        STB     o_run
        LBSR    put
co_d    LDB     #$7B
        LBSR    put
        CLRB
        LBRA    put

; notes_off: B0+ch 7B 00 for each channel used
notes_off
        PSHS    X
        LDY     #0
no_lp   LDX     #m_chans
        TFR     Y,D
        TST     B,X
        BEQ     no_nx
        BSR     ch_off
no_nx   LEAY    1,Y
        CMPY    #16
        BNE     no_lp
        PULS    X,PC

        IFDEF   MT32_PASS
; ---- midi_resume: on from where midi_silence stopped it ----------------------
midi_resume     EXPORT
midi_resume
        LDA     #$FF
        STA     o_run
        CLR     m_done
        RTS
        ENDC

; ---- midi_silence: every channel's notes off, all of it sent -----------------
midi_silence
        PSHS    X,Y
        LDB     #1
        LDX     #m_chans
        LDA     #16
ms_all  STB     ,X+
        DECA
        BNE     ms_all
        BSR     notes_off
ms_dr   LBSR    midi_drain
        LDB     q_tail
        CMPB    q_head
        BNE     ms_dr
        LDA     #1
        STA     m_done
        PULS    X,Y,PC

; ---- state ---------------------------------------------------------------------
sv5             RMB     1
sv6             RMB     1
m_blk           RMB     1
m_bblk          RMB     1
m_base          RMB     2
m_x             RMB     2
m_left          RMB     2               ; bytes of the track still to read
m_bleft         RMB     2
m_rem           RMB     2               ; ticks to the next event (signed)
m_done          RMB     1
i_run           RMB     1               ; the track's last status
o_run           RMB     1               ; the last status sent
t_st            RMB     1
m_chans         RMB     16
m_map           RMB     1               ; a part on channel 1: 0 none, 1 part 8, 2 part 4
        IFNDEF  MIDI_FIRQ_QUEUE
q_head          RMB     1
q_tail          RMB     1
queue           RMB     256
        ENDC

        ENDSECTION
