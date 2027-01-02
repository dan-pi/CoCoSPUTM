; CoCoSPUTM - standalone ML jukebox front end for the PCjr player
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; JUKEBOX.BIN is loaded from Disk BASIC, then owns the menu and playback loop.
; It uses Disk BASIC's sector routine to seek into MUSIC.DAT. The generated
; album and track tables are appended at $4800 by pcjrjukebox.py.

POLCAT          EQU     $A000
OUTCH           EQU     $A002
GMC_BOOT_SLOT   EQU     $47FF           ; disk build setting: 0 = auto
ALBUM_TABLE     EQU     $4800
TRACK_TABLE     EQU     $483C           ; five 12-byte album records
TRACK           EQU     $4FFF           ; header, then one PCjr resource
JBOX_CMD        EQU     $44FF
JBOX_SH         EQU     $44FD
JBOX_LP         EQU     $44FE

        SECTION code

jukebox_start   EXPORT
play_selected   IMPORT
jbox_gmc_slot   IMPORT
jbox_detect_audio IMPORT
jbox_mute_gmc   IMPORT

jukebox_start
        PSHS    CC,A,B,DP,X,Y,U
        CLR     JBOX_CMD
        CLR     JBOX_SH
        CLR     JBOX_LP
        LDA     GMC_BOOT_SLOT
        STA     jbox_gmc_slot
        JSR     jbox_detect_audio
        JSR     jbox_mute_gmc

main_menu
        LDA     #1
        STA     cur_album
menu_draw
        LBSR    clear_screen
        LBSR    put_cr
        LDX     #menu_title
        LBSR    put_string
        LDA     #1
        STA     album_loop
menu_albums
        LDA     #' '
        LBSR    put_char
        LDA     #' '
        LDB     album_loop
        CMPB    cur_album
        BNE     menu_marker
        LDA     #'>'
menu_marker
        LBSR    put_char
        LDA     #' '
        LBSR    put_char
        LDA     album_loop
        LBSR    album_ptr
        LDD     2,X
        LBSR    put_ptr_string
        LBSR    put_cr
        INC     album_loop
        LDA     album_loop
        CMPA    #6
        BLO     menu_albums
        LDA     #' '
        LBSR    put_char
        LDX     #menu_prompt
        LBSR    put_string
        LBSR    put_cr
        LDX     #gmc_prompt
        LBSR    put_string
        LDA     jbox_gmc_slot
        ADDA    #'0'
        LBSR    put_char
        LBSR    menu_frame
        LBSR    menu_highlight
menu_wait
        JSR     [POLCAT]
        BEQ     menu_wait
        CMPA    #'G'
        BEQ     menu_gmc
        CMPA    #$5E
        BEQ     menu_up
        CMPA    #$0A                    ; CoCo Down
        BEQ     menu_down
        CMPA    #$0D
        BEQ     menu_select
        CMPA    #'1'
        BLO     menu_wait
        CMPA    #'5'
        BHI     menu_wait
        SUBA    #'0'
        STA     cur_album
        BRA     menu_select
menu_gmc
        INC     jbox_gmc_slot
        LDA     jbox_gmc_slot
        CMPA    #4
        BLO     menu_mute_gmc
        CLR     jbox_gmc_slot
menu_mute_gmc
        JSR     jbox_mute_gmc
        LBRA    menu_draw
menu_up
        DEC     cur_album
        LBNE    menu_draw
        LDA     #5
        STA     cur_album
        LBRA    menu_draw
menu_down
        INC     cur_album
        LDA     cur_album
        CMPA    #6
        LBLO    menu_draw
        LBRA    main_menu
menu_select
        LDA     cur_album
        LBSR    album_ptr
        LDA     ,X
        STA     album_first
        LDA     1,X
        STA     album_count
        LDA     album_first
        STA     cur_track
        ADDA    album_count
        STA     album_end

track_loop
        LBSR    show_track
        LBSR    load_track
        LBCS    main_menu
        LBSR    play_selected
        LDA     JBOX_CMD
        CMPA    #4
        LBEQ    main_menu
        CMPA    #1
        BEQ     track_next
        CMPA    #2
        BEQ     track_prev
        CMPA    #7
        BEQ     album_previous
        CMPA    #8
        BEQ     album_next
        TST     JBOX_LP
        BNE     track_loop
        TST     JBOX_SH
        BNE     track_random
track_next
        INC     cur_track
        LDA     cur_track
        CMPA    album_end
        BLO     track_loop
        LBRA    main_menu
track_prev
        LDA     cur_track
        CMPA    album_first
        BHI     tp_dec
        LDA     album_first
        ADDA    album_count
        DECA
        STA     cur_track
        LBRA    track_loop
tp_dec  DEC     cur_track
        LBRA    track_loop
track_random
        LDA     rand_state
        LSRA
        BCC     tr_no_xor
        EORA    #$B8
tr_no_xor
        STA     rand_state
        ANDA    #$3F
tr_mod  CMPA    album_count
        BLO     tr_done
        SUBA    album_count
        BRA     tr_mod
tr_done ADDA    album_first
        STA     cur_track
        LBRA    track_loop

album_previous
        DEC     cur_album
        LBNE    menu_select
        LDA     #5
        STA     cur_album
        LBRA    menu_select
album_next
        INC     cur_album
        LDA     cur_album
        CMPA    #6
        LBLO    menu_select
        LDA     #1
        STA     cur_album
        LBRA    menu_select

; X = 12-byte album entry for A = album number (1-5).
album_ptr
        DECA
        LDB     #12
        MUL
        LDX     #ALBUM_TABLE
        LEAX    D,X
        RTS

; Render album title, credits and current track through Color BASIC's output
; vector. The playback routine draws the live reverse-video channel meter.
show_track
        LBSR    clear_screen
        LBSR    put_cr
        INC     $0089
        LDX     #playback_title
        LBSR    put_string
        INC     $0089
        LDA     cur_album
        LBSR    album_ptr
        STX     album_ptr_save
        LDD     2,X
        LBSR    put_ptr_string
        LBSR    put_cr
        LDX     album_ptr_save
        LDD     4,X
        LBSR    put_ptr_if_string
        LDX     album_ptr_save
        LDD     6,X
        LBSR    put_ptr_if_string
        LDX     album_ptr_save
        LDD     8,X
        LBSR    put_ptr_if_string
        LDX     album_ptr_save
        LDD     10,X
        LBSR    put_ptr_if_string
        INC     $0089
        LDX     #track_label
        LBSR    put_string
        LDA     cur_track
        SUBA    album_first
        INCA
        LBSR    put_num2
        LBSR    put_cr
        LDX     #$0570
        STX     $0088
        LDX     #control_album
        LBSR    put_string
        LDX     #$0590
        STX     $0088
        LDX     #control_track
        LBSR    put_string
        LDX     #$05B0
        STX     $0088
        LDX     #control_pause
        LBSR    put_string
        LDX     #$05D0
        STX     $0088
        LDX     #control_repeat
        LBSR    put_string
        LBSR    menu_frame
        RTS

put_ptr_if_string
        BEQ     pp_done
        INC     $0089
        LBSR    put_ptr_string
        LBSR    put_cr
pp_done RTS

put_ptr_string
        TFR     D,X
        LBSR    put_string
        RTS

put_string
        PSHS    X
        LDA     ,X+
        BEQ     ps_done
        STX     ,S
        JSR     [OUTCH]
        PULS    X
        BRA     put_string
ps_done PULS    X,PC

put_cr  LDA     #$0D
        JSR     [OUTCH]
        RTS

put_char
        JSR     [OUTCH]
        RTS

put_num2
        CLRB
pn_sub  CMPA    #10
        BLO     pn_out
        SUBA    #10
        INCB
        BRA     pn_sub
pn_out  PSHS    A
        TFR     B,A
        ADDA    #$30
        JSR     [OUTCH]
        PULS    A
        ADDA    #$30
        JSR     [OUTCH]
        RTS

clear_screen
        LDX     #$0400
        STX     $0088                  ; Color BASIC text cursor
        LDY     #512
        LDA     #$60                    ; VDG text space
cs_lp   STA     ,X+
        LEAY    -1,Y
        BNE     cs_lp
        RTS

; Album 1 starts on text row 6. Leave the border columns alone.
menu_highlight
        LDA     cur_album
        DECA
        LDB     #32
        MUL
        LDX     #$04C1
        LEAX    D,X
        LDB     #30
highlight_cell
        LDA     ,X
        ANDA    #$3F
        STA     ,X+
        DECB
        BNE     highlight_cell
        RTS

; Frame the menu using native 6847 character codes.
menu_frame
        LDX     #$0400
        LDU     #$05E0
        LDB     #32
        LDA     #$20
frame_edge
        STA     ,X+
        STA     ,U+
        DECB
        BNE     frame_edge
        LDX     #$0420
        LDB     #14
        LDA     #$20                    ; inverse space
frame_side
        STA     ,X
        STA     31,X
        LEAX    32,X
        DECB
        BNE     frame_side
        RTS

; Table entry: 16-bit MUSIC.DAT record number, 16-bit payload size.
load_track
        LDA     cur_track
        DECA
        LDB     #4
        MUL
        LDX     #TRACK_TABLE
        LEAX    D,X
        LDD     ,X
        SUBD    #1
        LSRA
        RORB
        STD     disk_sector
        LDA     #0
        RORA
        STA     sector_offset
        LDD     2,X
        STD     bytes_left
        LDU     #TRACK
        LDD     #$05C1
        STD     dots_cursor
load_sector
        ; The builder allocates MUSIC.DAT first, starting at granule 0.
        ; Logical sectors skip the directory track (physical track 17).
        LDD     disk_sector
        LDX     #0
seek_track
        CMPD    #18
        BLO     seek_done
        SUBD    #18
        LEAX    1,X
        BRA     seek_track
seek_done
        INCB
        STB     $00ED
        CMPX    #17
        BLO     seek_physical
        LEAX    1,X
seek_physical
        TFR     X,D
        STB     $00EC
        CLR     $00EB
        LDX     #sector_buffer
        STX     $00EE
        LDA     #2
        STA     $00EA
        PSHS    U
        JSR     [$C004]
        PULS    U
        TST     $00F0
        BNE     read_error
        LDX     dots_cursor
        CMPX    #$05CC
        BHS     dots_full
        LDA     #$6E                    ; period in VDG screen memory
        STA     ,X+
        STX     dots_cursor
dots_full
        LDX     #sector_buffer
        CLRA
        LDB     sector_offset
        LEAX    D,X
        CLR     sector_offset
        LDD     bytes_left
sector_copy
        PSHS    A
        LDA     ,X+
        STA     ,U+
        PULS    A
        SUBD    #1
        BEQ     load_done
        CMPX    #sector_buffer+256
        BLO     sector_copy
        STD     bytes_left
        INC     disk_sector+1
        BNE     load_sector
        INC     disk_sector
        BRA     load_sector
load_done
        ANDCC   #$FE
        RTS
read_error
        ORCC    #1
        RTS

menu_title      FCC     "     *** PCjr Jukebox ***"
                FCB     13,13
                FCC     "        Lucasfilm Games"
                FCB     13,13
                FCC     " Album:"
                FCB     13,0
menu_prompt     FCC     " UP/DOWN: SELECT ALBUM"
                FCB     13
                FCC     " ENTER: PLAY"
                FCB     0
gmc_prompt      FCC     " G: GMC SLOT (0=AUTO) "
                FCB     0
track_label     FCC     "TRACK "
                FCB     0
playback_title  FCC     "     *** PCjr Jukebox ***"
                FCB     13,13
                FCC     "        Lucasfilm Games"
                FCB     13,13,0
control_album   FCC     "UP/DOWN ALBUM"
                FCB     0
control_track   FCC     "L/R TRACK"
                FCB     0
control_pause   FCC     "P PAUSE"
                FCB     0
control_repeat  FCC     "S SHUFFLE R REP"
                FCB     0

bytes_left      RMB     2
cur_album       RMB     1
cur_track       RMB     1
album_first     RMB     1
album_count     RMB     1
album_end       RMB     1
album_loop      RMB     1
album_ptr_save  RMB     2
rand_state      FCB     $A7

disk_sector     RMB     2
sector_offset   RMB     1
dots_cursor     RMB     2
sector_buffer   RMB     256

        ENDSECTION
