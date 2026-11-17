; SPUTM-CoCo - Roland MT-32 music demo disks: Loom's tracks out of a MIDI
; Maestro, from Disk BASIC (rolandsound.py --disk makes the disk)
;
; LOADM"MTPLAY" once. A track is loaded in 16K parts at $4000 (each:
; POKE &H2006,part*2: EXEC &H2003 copies it up to blocks $00 on, 512K);
; then POKE &H2007-8 with its length and EXEC &H2000 plays it from there
; through mt32_player.asm until it ends or a key is pressed.
;
; Interrupts stay masked while it plays; ticks come from the vertical sync
; flag (PIA0 CB1), polled, the MIDI queue drained while it waits.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

PIA0_DA         EQU     $FF00
PIA0_DB         EQU     $FF02
PIA0_CB         EQU     $FF03
MMU_SLOT5       EQU     $FFA5
TRACK_BLK       EQU     $00

        SECTION code

start   EXPORT
midi_init       IMPORT
midi_begin      IMPORT
midi_tick       IMPORT
midi_drain      IMPORT
midi_silence    IMPORT

start   LBRA    play                    ; $2000
        LBRA    store                   ; $2003
part    FCB     0                       ; $2006: the part's first block
length  FDB     0                       ; $2007: the track's length

; store: $4000-$7FFF to blocks TRACK_BLK + part, + 1
store   PSHS    CC,A,B,X,Y,U
        ORCC    #$50
        LDA     MMU_SLOT5
        ANDA    #$3F
        PSHS    A
        LDA     part
        ADDA    #TRACK_BLK
        LDU     #$4000
        BSR     st_blk
        INCA
        BSR     st_blk
        PULS    A
        STA     MMU_SLOT5
        PULS    CC,A,B,X,Y,U,PC
st_blk  STA     MMU_SLOT5               ; 8K from U to block A ($A000)
        LDX     #$A000
st_cp   LDY     ,U++
        STY     ,X++
        CMPX    #$C000
        BNE     st_cp
        RTS

play    PSHS    CC,A,B,DP,X,Y,U
        ORCC    #$50
        JSR     midi_init
        LDA     #TRACK_BLK
        LDX     #0
        LDY     length
        JSR     midi_begin
        LDA     PIA0_DB                 ; (a stale sync)
pl_lp   JSR     midi_drain              ; wait for the vertical sync
        LDA     PIA0_CB
        BPL     pl_lp
        LDA     PIA0_DB
        JSR     midi_tick
        BEQ     pl_end
        CLR     PIA0_DB                 ; a key down? (all columns)
        LDA     PIA0_DA
        LDB     #$FF
        STB     PIA0_DB
        ANDA    #$7F
        CMPA    #$7F
        BEQ     pl_lp
pl_end  JSR     midi_silence
pl_key  CLR     PIA0_DB                 ; let the key go first
        LDA     PIA0_DA
        LDB     #$FF
        STB     PIA0_DB
        ANDA    #$7F
        CMPA    #$7F
        BNE     pl_key
        PULS    CC,A,B,DP,X,Y,U,PC

        ENDSECTION
