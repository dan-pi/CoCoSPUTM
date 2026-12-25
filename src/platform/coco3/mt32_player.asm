; SPUTM-CoCo - Loom's Roland MT-32 music, out of a MIDI cartridge
;
; The track is the Roland upgrade's resource as it is (rolandsound.py: one
; byte in front, 1 if it loops), played as ScummVM's MidiParser_RO reads it:
;   F0 n / F1 n   a delay of n / 256 + n ticks (4 every 1/60 s)
;   Ax            a marker;  8x 9x Bx Ex  two data bytes;  Cx Dx  one
;   (a data byte where a status should be: the last status again)
;   FF            the end: it loops;  00 (or the track's end) the end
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
        RTS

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
        LDA     B,X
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
        LDA     q_head
        LDB     1,S
        STB     A,X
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
        LBSR    map_out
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
        BEQ     mt_lp                   ; a marker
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
        ANDB    #$0F                    ; this channel has been used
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

; notes_off: B0+ch 7B 00 for each channel used
notes_off
        PSHS    X
        LDY     #0
no_lp   LDX     #m_chans
        TFR     Y,D
        TST     B,X
        BEQ     no_nx
        ORB     #$B0
        CMPB    o_run
        BEQ     no_d
        STB     o_run
        LBSR    put
no_d    LDB     #$7B
        LBSR    put
        CLRB
        LBSR    put
no_nx   LEAY    1,Y
        CMPY    #16
        BNE     no_lp
        PULS    X,PC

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
        IFNDEF  MIDI_FIRQ_QUEUE
q_head          RMB     1
q_tail          RMB     1
queue           RMB     256
        ENDC

        ENDSECTION
