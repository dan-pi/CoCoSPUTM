; SPUTM-CoCo - AdLib music demo disks: play one track on the SuperSprite
; FM+ (YM2413), from Disk BASIC
;
; LOADM"ADPLAY" once, then for each track LOADM"Tn":EXEC&H2000 (PLAY.BAS
; does it). A track file loads at $2800: the track in the CoCo's form
; (adlibsound.py: its header, then the game's own AdLib track), played by
; opll_player.asm until it ends or a key is pressed; then back to BASIC.
;
; Interrupts stay masked while it plays (the player borrows slots 5-6);
; ticks come from the vertical sync flag (PIA0 CB1), polled.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

PIA0_DA         EQU     $FF00
PIA0_CA         EQU     $FF01
PIA0_DB         EQU     $FF02
PIA0_CB         EQU     $FF03
PIA1_CB         EQU     $FF23
OPLL_REG        EQU     $FF76
OPLL_DATA       EQU     $FF77
TRACK_BLK       EQU     $39             ; Disk BASIC's map: $2000-$3FFF
TRACK_OFF       EQU     $0800           ; ($2800 in that block)

        SECTION code

start   EXPORT
fm_write        EXPORT
adlib_begin     IMPORT
adlib_tick      IMPORT
adlib_silence   IMPORT

start   PSHS    CC,A,B,DP,X,Y,U
        ORCC    #$50
        LDA     PIA0_CA                 ; the sound switch, as BASIC had it
        STA     sv_ca
        LDA     PIA0_CB
        STA     sv_cb
        LDA     PIA1_CB
        STA     sv_1cb
        LDA     PIA0_CA                 ; the cartridge to the speaker
        ANDA    #$F7
        STA     PIA0_CA
        LDA     PIA0_CB
        ORA     #$08
        STA     PIA0_CB
        LDA     PIA1_CB                 ; sound on
        ORA     #$08
        STA     PIA1_CB
        LDA     #TRACK_BLK
        LDX     #TRACK_OFF
        JSR     adlib_begin
        LDA     PIA0_DB                 ; (a stale sync)
pl_lp   LDA     PIA0_CB                 ; wait for the vertical sync
        BPL     pl_lp
        LDA     PIA0_DB
        JSR     adlib_tick
        BEQ     pl_end
        CLR     PIA0_DB                 ; a key down? (all columns)
        LDA     PIA0_DA
        LDB     #$FF
        STB     PIA0_DB
        ANDA    #$7F
        CMPA    #$7F
        BEQ     pl_lp
pl_end  JSR     adlib_silence
        LDA     sv_ca                   ; the switch back
        STA     PIA0_CA
        LDA     sv_cb
        STA     PIA0_CB
        LDA     sv_1cb
        STA     PIA1_CB
pl_key  CLR     PIA0_DB                 ; let the key go first
        LDA     PIA0_DA
        LDB     #$FF
        STB     PIA0_DB
        ANDA    #$7F
        CMPA    #$7F
        BNE     pl_key
        PULS    CC,A,B,DP,X,Y,U,PC

; fm_write: YM2413 register A = value B (as sound_asm.asm's). Trashes A.
fm_write
        STA     OPLL_REG
        NOP
        NOP
        NOP
        NOP
        NOP
        NOP
        STB     OPLL_DATA
        LDA     #11
fw_wait DECA
        BNE     fw_wait
        RTS

sv_ca   RMB     1
sv_cb   RMB     1
sv_1cb  RMB     1

        ENDSECTION
