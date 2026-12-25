; SPUTM-CoCo - software cursor drawing in 6809 assembly
;
; C interface (cursor.h):
;   void cursor_draw(uint8_t screen_block, uint16_t x, uint8_t y, uint8_t colour);
;   void cursor_erase(void);
;
; cursor_init (C) builds the cross as a list of pixel offsets in
; _cursor_pix_dx/_cursor_pix_dy (_cursor_num_pix entries). cursor_draw walks
; that list, maps each screen row into the data window (slots 4-5) once,
; saves the byte under each cross pixel and writes the colour nibble.
; cursor_erase puts the saved bytes back in reverse order. Both leave the
; data window mapped as they found it.
;
; CMOC calling convention: arguments on the stack, each byte argument
; widened to 16 bits (value in the low byte); U and Y must be preserved.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

MMU_SLOT4       EQU     $FFA4
MMU_SLOT5       EQU     $FFA5
DATA_WINDOW     EQU     $8000
BYTES_PER_ROW   EQU     160
SCREEN_W        EQU     320
        IFDEF   LOOM_TALL
SCREEN_H        EQU     223             ; (the last row is B's first line)
        ELSE
SCREEN_H        EQU     200
        ENDC
HOTSPOT         EQU     7
MAX_SAVED       EQU     48

        SECTION code
        IFDEF   SPLIT_SCROLL
        IMPORT  _split_row0
        IMPORT  _split_rows
        ENDC

_cursor_draw            EXPORT
_cursor_erase           EXPORT
_cursor_pix_dx          IMPORT
_cursor_pix_dy          IMPORT
_cursor_num_pix         IMPORT
scr_xoff_of             IMPORT          ; actor_asm.asm
scr_open_line           IMPORT
scr_slide               IMPORT
map_save_all            IMPORT          ; room_asm.asm
map_restore_all         IMPORT
        IFNDEF  SPLIT_SCROLL
_text_shift             EXPORT
        ENDC

; ---- map_row: map screen row A into slots 4-5, set cur_ptr -------------
; In: A = row (0-199), saved_block set. Trashes D. Keeps X, Y, U.
map_row                                 ; A = row: rows are 256 bytes
        STA     cur_row
        TFR     A,B
        LSRA
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    saved_block
        STA     MMU_SLOT4
        INCA
        STA     MMU_SLOT5
        TFR     B,A
        ANDA    #$1F
        ADDA    #DATA_WINDOW/256
        LDB     cur_xoff                ; from the screen's offset
        IFDEF   SPLIT_SCROLL
        PSHS    B
        LDB     cur_row
        SUBB    _split_row0
        CMPB    _split_rows
        PULS    B
        BLO     mr_off
        CLRB                            ; (a text row)
mr_off
        ENDC
        STD     cur_ptr
        RTS

_cursor_draw
        PSHS    U,Y
        JSR     save_window
        LDA     7,S
        STA     saved_block
        JSR     scr_xoff_of
        STB     cur_xoff
        LDD     8,S
        SUBD    #HOTSPOT
        STD     cur_left
        CLRA
        LDB     11,S
        SUBD    #HOTSPOT
        STD     cur_top
        LDB     13,S
        ANDB    #$0F
        STB     col_lo
        LSLB
        LSLB
        LSLB
        LSLB
        STB     col_hi
        CLR     num_saved
        ; fast path: the whole cross on screen (all but the edges)
        LDD     cur_left
        CMPD    #SCREEN_W-15
        BHI     slow                    ; (unsigned: negative is huge)
        LDD     cur_top
        CMPD    #SCREEN_H-15
        BHI     slow
        LBRA    fast
slow
        LDA     #$FF
        STA     cur_row
        CLR     idx

draw_loop
        LDB     idx
        CMPB    _cursor_num_pix
        LBHS    draw_done
        LDX     #_cursor_pix_dy
        LDB     B,X
        CLRA
        ADDD    cur_top                 ; py
        BMI     draw_next
        CMPD    #SCREEN_H
        BHS     draw_next
        STB     py8
        LDB     idx
        LDX     #_cursor_pix_dx
        LDB     B,X
        CLRA
        ADDD    cur_left                ; px
        BMI     draw_next
        CMPD    #SCREEN_W
        BHS     draw_next
        STB     px_lo                   ; bit 0 = odd pixel
        LSRA
        RORB                            ; B = px >> 1 (0-159)
        STB     col8
        LDA     py8
        CMPA    cur_row
        BEQ     draw_mapped
        JSR     map_row
draw_mapped
        LDX     cur_ptr
        LDB     col8
        ABX                             ; X -> screen byte
        LDB     num_saved               ; save row, column, old value
        CMPB    #MAX_SAVED
        BHS     draw_done
        LDY     #saved_row
        LDA     py8
        STA     B,Y
        LDY     #saved_col
        LDA     col8
        STA     B,Y
        LDY     #saved_val
        LDA     ,X
        STA     B,Y
        INC     num_saved
        LDB     px_lo
        BITB    #1
        BNE     draw_odd
        ANDA    #$0F                    ; even pixel: high nibble
        ORA     col_hi
        STA     ,X
        BRA     draw_next
draw_odd
        ANDA    #$F0                    ; odd pixel: low nibble
        ORA     col_lo
        STA     ,X
draw_next
        INC     idx
        LBRA    draw_loop
draw_done
        JSR     restore_window
        PULS    U,Y,PC

; ---- cursor_erase ------------------------------------------------------
_cursor_erase
        PSHS    Y
        JSR     save_window
        LDA     _cursor_fast_mode
        BEQ     erase_slow
        CLR     _cursor_fast_mode
        LDA     fast_blk                ; put the saved bytes back, last first
        STA     MMU_SLOT4
        INCA
        STA     MMU_SLOT5
        PSHS    U
        LDU     fast_end
fe_loop CMPU    #fast_save
        BLS     fe_done
        LEAU    -3,U
        LDX     ,U
        LDA     2,U
        STA     ,X
        BRA     fe_loop
fe_done PULS    U
        JSR     restore_window
        PULS    Y,PC
erase_slow
        LDA     #$FF
        STA     cur_row
erase_loop
        LDB     num_saved
        BEQ     erase_done
        DECB
        STB     num_saved
        LDY     #saved_row
        LDA     B,Y
        CMPA    cur_row
        BEQ     erase_mapped
        JSR     map_row
        LDB     num_saved
erase_mapped
        LDX     cur_ptr
        LDY     #saved_col
        LDB     B,Y                     ; column (0-159), unsigned via ABX
        ABX
        LDB     num_saved
        LDY     #saved_val
        LDA     B,Y
        STA     ,X
        BRA     erase_loop
erase_done
        JSR     restore_window
        PULS    Y,PC

; ---- fast path ----------------------------------------------------------------
; The cross is 15 x 15 pixels, so it spans at most 2,400 bytes of screen:
; map the two blocks from its top-left byte once, then each pixel is that
; byte plus an offset from _cursor_off (built by cursor_init for an even and
; an odd left edge; bit 15 set = the low nibble, the odd pixel).
fast
        IFDEF   SPLIT_SCROLL
        CLR     fast_xoff
        LDA     cur_xoff
        BEQ     f_go
        LDA     cur_top+1
        SUBA    _split_row0
        BLO     f_above
        CMPA    _split_rows
        BHS     f_go                    ; all below the picture
        ADDA    #15                     ; does it end inside?
        BCS     f_across
        CMPA    _split_rows
        BHI     f_across
        LDA     cur_xoff
        STA     fast_xoff
        BRA     f_go
f_above ADDA    #14                     ; its last row is past the top?
        BCC     f_go                    ; no: all above
f_across LBRA   slow
f_go
        ENDC
        LDD     cur_left
        LSRA
        RORB
        IFDEF   SPLIT_SCROLL
        ADDB    fast_xoff
        ELSE
        ADDB    cur_xoff
        ENDC
        LDA     cur_top+1               ; byte offset of the top-left corner
        STD     tmp16
        LSRA
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    saved_block
        STA     fast_blk
        STA     MMU_SLOT4
        INCA
        STA     MMU_SLOT5
        LDD     tmp16
        ANDA    #$1F
        ADDD    #DATA_WINDOW
        STD     fast_base
        LDY     #_cursor_off            ; even left edge
        LDB     cur_left+1
        BITB    #1
        BEQ     f_even
        LDY     #_cursor_off+2*MAX_SAVED
f_even  LDB     _cursor_num_pix
        BEQ     f_out
        STB     fast_cnt
        LDU     #fast_save
f_loop  LDD     ,Y++
        BMI     f_odd
        ADDD    fast_base
        TFR     D,X
        LDA     ,X
        STX     ,U++
        STA     ,U+
        ANDA    #$0F                    ; even pixel: high nibble
        ORA     col_hi
        STA     ,X
        DEC     fast_cnt
        BNE     f_loop
        BRA     f_out
f_odd   ANDA    #$7F
        ADDD    fast_base
        TFR     D,X
        LDA     ,X
        STX     ,U++
        STA     ,U+
        ANDA    #$F0                    ; odd pixel: low nibble
        ORA     col_lo
        STA     ,X
        DEC     fast_cnt
        BNE     f_loop
f_out   STU     fast_end
        LDA     #1
        STA     _cursor_fast_mode
        JSR     restore_window
        PULS    U,Y,PC

; In the code section: in the engine this is the cursor's own bank (RAM),
; which keeps the crowded always-mapped data block free of it.
_cursor_off             EXPORT
_cursor_fast_mode       EXPORT
_cursor_off     RMB     4*MAX_SAVED     ; offsets for an even, then an odd left edge
_cursor_fast_mode RMB   1
fast_blk        RMB     1
        IFDEF   SPLIT_SCROLL
fast_xoff       RMB     1
        ENDC
fast_base       RMB     2
fast_cnt        RMB     1
fast_end        RMB     2
fast_save       RMB     3*MAX_SAVED     ; address and old byte of each pixel

        IFNDEF  SPLIT_SCROLL
; ---- text_shift(screen_block, from, to, row0, rows) ---------------------------
; Move what shows on rows row0.. from offset `from` to offset `to` (when the
; screen's horizontal offset changes, for the text rows, which don't
; scroll). Leaves IRQ/FIRQ masks unchanged, like the room/actor helpers.
; Stack: 0 CC, 1-4 Y,U, 5-6 return, 8 screen_block, 10 from,
; 12 to, 14 row0, 16 rows.
_text_shift
        PSHS    Y,U
        PSHS    CC
        JSR     map_save_all
        LDA     16,S
        LBEQ    ts_out
        STA     ts_n
        LDA     8,S
        LDB     14,S
        JSR     scr_open_line
ts_row  TFR     X,Y                     ; Y = the row
        LDB     10,S
        ABX
        TFR     X,U                     ; U = source
        TFR     Y,X
        LDB     12,S
        ABX                             ; X = destination
        LDA     #40
        STA     ts_cnt
        LDB     12,S
        CMPB    10,S
        BHI     ts_down
ts_up   LDD     ,U++                    ; to the left: first to last
        STD     ,X++
        LDD     ,U++
        STD     ,X++
        DEC     ts_cnt
        BNE     ts_up
        BRA     ts_next
ts_down LEAU    160,U                   ; to the right: last to first
        LEAX    160,X
ts_dn   LDD     ,--U
        STD     ,--X
        LDD     ,--U
        STD     ,--X
        DEC     ts_cnt
        BNE     ts_dn
ts_next TFR     Y,X                     ; next row
        LEAX    256,X
        CMPX    #$E000
        BLO     ts_ok
        JSR     scr_slide
ts_ok   DEC     ts_n
        BNE     ts_row
ts_out  JSR     map_restore_all
        PULS    CC
        PULS    Y,U,PC
        ENDC

; Kept for gfx_coco.c's scrolling (the objects of this redraw and the last),
; here in its bank rather than in the crowded always-mapped memory.
TRACK_MAX       EQU     16
        IFNDEF  SCUMM_V3_FH_LIVE
_co_src         EXPORT
_po_src         EXPORT
_co_x           EXPORT
_po_x           EXPORT
_co_y           EXPORT
_po_y           EXPORT
_co_w           EXPORT
_po_w           EXPORT
_co_h           EXPORT
_po_h           EXPORT
_po_hit         EXPORT
_co_end         EXPORT
_po_end         EXPORT
_co_src         RMB     2*TRACK_MAX
_po_src         RMB     2*TRACK_MAX
_co_x           RMB     TRACK_MAX
_po_x           RMB     TRACK_MAX
_co_y           RMB     TRACK_MAX
_po_y           RMB     TRACK_MAX
_co_w           RMB     TRACK_MAX
_po_w           RMB     TRACK_MAX
_co_h           RMB     TRACK_MAX
_po_h           RMB     TRACK_MAX
_po_hit         RMB     TRACK_MAX
_co_end         RMB     2*TRACK_MAX
_po_end         RMB     2*TRACK_MAX
        ENDC
; actor canvases kept from the last frame (gfx_coco.c): per drawn actor
        IFDEF   SCUMM_V3_13_ACTORS
DRAWN_MAX       EQU     10              ; (MAX_DRAWN, gfx_coco.c)
        ELSE
DRAWN_MAX       EQU     8
        ENDC
CEL_MAX         EQU     16
_ak_canvas      EXPORT
_ak_sx          EXPORT
_ak_sy          EXPORT
_ak_w           EXPORT
_ak_h           EXPORT
_ak_pal         EXPORT
_ak_epoch       EXPORT
_ak_mask        EXPORT
_ak_ncel        EXPORT
_ak_h1          EXPORT
_ak_h2          EXPORT
_ac_ptr         EXPORT
_ac_x           EXPORT
_ac_y           EXPORT
_ac_mir         EXPORT
_ak_canvas      RMB     2*DRAWN_MAX
_ak_sx          RMB     2*DRAWN_MAX
        IFDEF   SCUMM_V3
_ak_sy          RMB     DRAWN_MAX*2
        ELSE
_ak_sy          RMB     DRAWN_MAX
        ENDC
_ak_w           RMB     DRAWN_MAX
_ak_h           RMB     DRAWN_MAX
_ak_pal         RMB     DRAWN_MAX
_ak_epoch       RMB     DRAWN_MAX
_ak_mask        RMB     DRAWN_MAX
_ak_ncel        RMB     DRAWN_MAX
_ak_h1          RMB     2*DRAWN_MAX
_ak_h2          RMB     2*DRAWN_MAX
_ac_ptr         RMB     2*CEL_MAX       ; this actor's cels, until it ends
_ac_x           RMB     CEL_MAX
_ac_y           RMB     CEL_MAX
_ac_mir         RMB     CEL_MAX
_dm_s0          EXPORT
_dm_s1          EXPORT
_dm_r0          EXPORT
_dm_r1          EXPORT
_act_ver        EXPORT
_shown_ver      EXPORT
_dm_s0          RMB     12
_dm_s1          RMB     12
_dm_r0          RMB     12
_dm_r1          RMB     12
_act_ver        RMB     DRAWN_MAX
_t_s0           EXPORT
_t_s1           EXPORT
_t_r0           EXPORT
_t_r1           EXPORT
_t_s0           RMB     6
_t_s1           RMB     6
_t_r0           RMB     6
_t_r1           RMB     6
_shown_ver      RMB     2*DRAWN_MAX
ts_n            RMB     1
ts_cnt          RMB     1

; ---- save_window / restore_window: data window slots 4-5 ----------------
save_window
        LDA     MMU_SLOT4
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        STA     win_save
        LDA     MMU_SLOT5
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        STA     win_save+1
        RTS
restore_window
        LDA     win_save
        STA     MMU_SLOT4
        LDA     win_save+1
        STA     MMU_SLOT5
        RTS

        ENDSECTION

        SECTION bss

_cursor_num_saved       EXPORT
_cursor_num_saved
num_saved       RMB     1
saved_block     RMB     1
cur_row         RMB     1
cur_ptr         RMB     2
cur_left        RMB     2
cur_top         RMB     2
col_lo          RMB     1
col_hi          RMB     1
idx             RMB     1
py8             RMB     1
px_lo           RMB     1
col8            RMB     1
tmp16           RMB     2
cur_xoff        RMB     1
win_save        RMB     2
saved_row       RMB     MAX_SAVED
saved_col       RMB     MAX_SAVED
saved_val       RMB     MAX_SAVED

        ENDSECTION

