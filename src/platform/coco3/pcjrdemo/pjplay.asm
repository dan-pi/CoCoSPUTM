; CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; PCjr music demo disks: play one track, from Disk BASIC
;
; LOADM"PJPLAY" once, then for each track LOADM"Tn":EXEC&H2000 (PLAY.BAS
; does it). A track file loads at $4FFF: one byte, the resource's header
; length (4 or 6), then the DOS game's PCjr sound resource itself. It plays
; through pcjr_player.asm - on a Games Master Cartridge if one is found
; (its own chip), else on the Speech/Sound Cartridge (converted to the AY
; as it plays) - until it ends or a key is pressed, then returns to BASIC.
;
; Interrupts stay masked while it plays (the player borrows slots 5-6,
; where Disk BASIC's IRQ code lives); ticks come from the vertical sync
; flag (PIA0 CB1), polled.


PIA0_DA         EQU     $FF00
PIA0_CA         EQU     $FF01
PIA0_DB         EQU     $FF02
PIA0_CB         EQU     $FF03
PIA1_CB         EQU     $FF23
SSC_RESET       EQU     $FF7D
SSC_PORT        EQU     $FF7E
SLOW_SPEED      EQU     $FFD8
TRACK           EQU     $4FFF           ; header length, then the resource
TRACK_BLK       EQU     $3A             ; Disk BASIC's map: $4000-$5FFF
TRACK_OFF       EQU     $1000           ; ($5000 in that block)
JBOX_CMD        EQU     $44FF           ; BASIC reads 0=end, 1=next, 2=back
JBOX_SH         EQU     $44FD           ; shuffle toggle, visible to BASIC
JBOX_LP         EQU     $44FE           ; loop toggle, visible to BASIC

        SECTION code

start   EXPORT
play_loaded EXPORT
play_selected EXPORT
jbox_gmc_slot EXPORT
jbox_detect_audio EXPORT
jbox_mute_gmc EXPORT
q_pair  EXPORT
pcjr_begin      IMPORT
pcjr_tick       IMPORT
pcjr_silence    IMPORT
pcjr_resume     IMPORT
_gmc_detect     IMPORT
_pj_dev         IMPORT
_gmc_slot       IMPORT
_pj_hdr         IMPORT
_pj_hz          IMPORT
_pj_meter       IMPORT
_pj_meter_update IMPORT

start
play_loaded
        CLR     jbox_gmc_slot
        JSR     jbox_detect_audio
play_selected
        PSHS    CC,A,B,DP,X,Y,U
        LDD     #$FFFF
        STD     meter_previous
        STD     meter_previous+2
        ORCC    #$50
        CLR     JBOX_CMD
        LDA     #1
        STA     meter_ticks
        JSR     detect_pal
        STA     _pj_hz
        LDA     PIA0_CA                 ; the sound switch, as BASIC had it
        STA     sv_ca
        LDA     PIA0_CB
        STA     sv_cb
        LDA     PIA1_CB
        STA     sv_1cb
        LDA     TRACK
        STA     _pj_hdr
        LDB     jbox_gmc_slot
        BNE     st_device
        LDB     detected_audio
st_device
        TSTB
        BEQ     st_ssc
        DECB
        STB     _gmc_slot
        LDA     #1
        STA     _pj_dev
        BRA     st_go
st_ssc  CLR     _pj_dev
        LBSR    ssc_init
st_go   LDA     PIA0_CA                 ; the cartridge to the speaker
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
        JSR     pcjr_begin
        LDA     PIA0_DB                 ; (a stale sync)
pl_lp   LDA     PIA0_CB                 ; wait for the vertical sync
        BPL     pl_lp
        LDA     PIA0_DB
        JSR     pcjr_tick
        LBEQ    pl_end
        DEC     meter_ticks
        BNE     pl_controls
        LDA     #4
        STA     meter_ticks
        JSR     _pj_meter_update
        LBSR    meter_draw
pl_controls
        JSR     jbox_key
        CMPA    #1                      ; right arrow: next track
        LBEQ    pl_next
        CMPA    #2                      ; left arrow: previous track
        LBEQ    pl_back
        CMPA    #3                      ; P: pause / resume
        BEQ     pl_pause_start
        CMPA    #7
        LBEQ    pl_album
        CMPA    #8
        LBEQ    pl_album
        CMPA    #5
        BEQ     pl_shuffle
        CMPA    #6
        BEQ     pl_loop
        LBRA    pl_lp
pl_shuffle
        LDA     JBOX_SH
        EORA    #1
        STA     JBOX_SH
        LDB     #5
        JSR     wait_control_release
        BRA     pl_lp
pl_loop  LDA     JBOX_LP
        EORA    #1
        STA     JBOX_LP
        LDB     #6
        JSR     wait_control_release
        BRA     pl_lp
pl_pause_start
        JSR     pcjr_silence
pl_prelease
        LDA     PIA0_CB
        BPL     pl_prelease
        LBSR    jbox_key
        CMPA    #3
        BEQ     pl_prelease
pl_paused
        LDA     PIA0_CB
        BPL     pl_paused
        LBSR    jbox_key
        CMPA    #3
        BEQ     pl_resume_wait
        CMPA    #7
        LBEQ    pl_album
        CMPA    #8
        LBEQ    pl_album
        CMPA    #5
        BEQ     pl_pause_shuffle
        CMPA    #6
        BEQ     pl_pause_loop
        BRA     pl_paused
pl_pause_shuffle
        LDA     JBOX_SH
        EORA    #1
        STA     JBOX_SH
        LDB     #5
        JSR     wait_control_release
        BRA     pl_paused
pl_pause_loop
        LDA     JBOX_LP
        EORA    #1
        STA     JBOX_LP
        LDB     #6
        JSR     wait_control_release
        BRA     pl_paused
pl_resume_wait
pl_prel2
        LDA     PIA0_CB
        BPL     pl_prel2
        LBSR    jbox_key
        CMPA    #3
        BEQ     pl_prel2
        JSR     pcjr_resume
        LBRA    pl_lp
pl_album STA    JBOX_CMD
        BRA     pl_end
pl_next LDA     #1
        STA     JBOX_CMD
        BRA     pl_end
pl_back LDA     #2
        STA     JBOX_CMD
pl_end  JSR     pcjr_silence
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

; The probe mutes its test tones before returning. Cache the result so
; loading or changing tracks does not start another probe.
jbox_detect_audio
        LDA     PIA0_CA
        LDB     PIA0_CB
        PSHS    D
        LDA     PIA1_CB
        PSHS    A
        JSR     _gmc_detect
        STB     detected_audio
        PULS    A
        STA     PIA1_CB
        PULS    D
        STA     PIA0_CA
        STB     PIA0_CB
        RTS

; Silence a manually selected cartridge immediately as well.
jbox_mute_gmc
        LDB     jbox_gmc_slot
        BEQ     jmg_done
        DECB
        STB     _gmc_slot
        LDA     #1
        STA     _pj_dev
        JSR     pcjr_silence
jmg_done RTS

; Four small reverse-video bars for the PCjr tone and noise channels.
; Text mode screen memory is $0400-$05FF; rows 11-14 are kept clear by the
; track prompts, and $A0 is a reverse-video space on the CoCo character set.
meter_draw
        LDD     _pj_meter
        CMPD    meter_previous
        BNE     meter_changed
        LDD     _pj_meter+2
        CMPD    meter_previous+2
        BNE     meter_changed
        RTS
meter_changed
        LDD     _pj_meter
        STD     meter_previous
        LDD     _pj_meter+2
        STD     meter_previous+2
        LDX     #$0561
        LDA     #$31                    ; 1:
        STA     ,X+
        LDA     #$3A
        STA     ,X+
        LDA     #$20
        STA     ,X+
        LDA     _pj_meter
        LBSR    meter_bar
        LDX     #$0581
        LDA     #$32                    ; 2:
        STA     ,X+
        LDA     #$3A
        STA     ,X+
        LDA     #$20
        STA     ,X+
        LDA     _pj_meter+1
        LBSR    meter_bar
        LDX     #$05A1
        LDA     #$33                    ; 3:
        STA     ,X+
        LDA     #$3A
        STA     ,X+
        LDA     #$20
        STA     ,X+
        LDA     _pj_meter+2
        LBSR    meter_bar
        LDX     #$05C1
        LDA     #$4E                    ; N:
        STA     ,X+
        LDA     #$3A
        STA     ,X+
        LDA     #$20
        STA     ,X+
        LDA     _pj_meter+3
        LBSR    meter_bar
        RTS

meter_bar
        STA     meter_level
        CLR     meter_index
        LDB     #8
mb_lp   LDA     meter_index
        CMPA    meter_level
        BLO     mb_on
        LDA     #$60
        BRA     mb_store
mb_on   LDA     #$20
mb_store
        STA     ,X+
        INC     meter_index
        DECB
        BNE     mb_lp
        RTS

; Return A=1 next, 2 back, 3 pause, 4 stop, 5 shuffle, 6 repeat.
jbox_key
        LDA     #$FE                    ; P: row 2, column 0
        STA     PIA0_DB
        LDA     PIA0_DA
        BITA    #$04
        BEQ     jk_p
        LDA     #$BF                    ; right arrow: row 3, column 6
        STA     PIA0_DB
        LDA     PIA0_DA
        BITA    #$08
        BEQ     jk_n
        LDA     #$DF                    ; left arrow: row 3, column 5
        STA     PIA0_DB
        LDA     PIA0_DA
        BITA    #$08
        BEQ     jk_b
        LDA     #$F7                    ; Up: row 3, column 3
        STA     PIA0_DB
        LDA     PIA0_DA
        BITA    #$08
        BEQ     jk_up
        LDA     #$EF                    ; Down: row 3, column 4
        STA     PIA0_DB
        LDA     PIA0_DA
        BITA    #$08
        BEQ     jk_down
        LDA     #$F7                    ; S: row 2, column 3
        STA     PIA0_DB
        LDA     PIA0_DA
        BITA    #$04
        BEQ     jk_s
        LDA     #$FB                    ; R: row 2, column 2
        STA     PIA0_DB
        LDA     PIA0_DA
        BITA    #$04
        BEQ     jk_l
        LDA     #0
        STA     PIA0_DB
        LDA     PIA0_DA
        LDB     #$FF
        STB     PIA0_DB
        ANDA    #$7F
        CMPA    #$7F
        BEQ     jk_none
        LDA     #4                      ; any other key: return to the menu
        RTS
jk_up   LDA     #$FF
        STA     PIA0_DB
        LDA     #7
        RTS
jk_down LDA     #$FF
        STA     PIA0_DB
        LDA     #8
        RTS
jk_none CLRA
        RTS
jk_p    LDA     #$FF
        STA     PIA0_DB
        LDA     #3
        RTS
jk_n    LDA     #$FF
        STA     PIA0_DB
        LDA     #1
        RTS
jk_b    LDA     #$FF
        STA     PIA0_DB
        LDA     #2
        RTS
jk_s    LDA     #$FF
        STA     PIA0_DB
        LDA     #5
        RTS
jk_l    LDA     #$FF
        STA     PIA0_DB
        LDA     #6
        RTS

; B holds the key's command number; wait until it is released.
wait_control_release
        PSHS    B
wcr_lp  JSR     jbox_key
        CMPA    ,S
        BEQ     wcr_lp
        PULS    B,PC

; Measure one full low interval of the vertical-sync signal. At the normal
; 0.89 MHz BASIC clock the tight loop is about 930 counts on NTSC and 1,115
; on PAL; the midpoint threshold distinguishes 60 Hz from 50 Hz without
; changing the display or CPU clock.
detect_pal
dp_hi   LDA     PIA0_CB
        BPL     dp_hi
        LDA     PIA0_DB                 ; acknowledge the first sync
        LDX     #0
dp_count LDA    PIA0_CB
        BMI     dp_done
        LEAX    1,X
        BRA     dp_count
dp_done CMPX    #1024
        BLO     dp_ntsc
        LDA     #50
        RTS
dp_ntsc LDA     #60
        RTS

; ---- the Speech/Sound Cartridge --------------------------------------------
; ssc_init: reset it and put it in direct sound-chip mode, silent.
ssc_init
        LDA     #0
        STA     SLOW_SPEED
        LDA     #1
        STA     SSC_RESET
        LDX     #200
si_w1   LEAX    -1,X
        BNE     si_w1
        CLR     SSC_RESET
        LDX     #3000                   ; its controller starts up
si_w2   LEAX    -1,X
        BNE     si_w2
        LDA     #$AF                    ; direct sound-chip mode
        BSR     ssc_send
        LDD     #$07FF                  ; mixer off, volumes 0
        BSR     q_pair
        LDD     #$0800
        BSR     q_pair
        LDD     #$0900
        BSR     q_pair
        LDD     #$0A00
        BSR     q_pair
        RTS

; ssc_send: A to the cartridge once it says it's ready (bit 7)
ssc_send
        PSHS    A
        LDA     #0
        STA     SLOW_SPEED
        PULS    A
        LDX     #4000
ss_w    LDB     SSC_PORT
        BMI     ss_rdy
        LEAX    -1,X
        BNE     ss_w
ss_rdy  LDB     #20                     ; (it finishes with the last byte)
ss_d    DECB
        BNE     ss_d
        STA     SSC_PORT
        RTS

; q_pair: AY register A = B (the player's call)
q_pair  PSHS    D,X
        BSR     ssc_send
        LDA     1,S
        BSR     ssc_send
        PULS    D,X,PC

sv_ca   RMB     1
sv_cb   RMB     1
sv_1cb  RMB     1
meter_level RMB  1
meter_index RMB  1
meter_previous RMB 4
meter_ticks    RMB 1
jbox_gmc_slot  RMB 1
detected_audio RMB 1

        ENDSECTION
