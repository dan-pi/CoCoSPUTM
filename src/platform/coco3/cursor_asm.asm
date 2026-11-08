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
SCREEN_H        EQU     200
HOTSPOT         EQU     7
MAX_SAVED       EQU     48

        SECTION code

_cursor_draw            EXPORT
_cursor_erase           EXPORT
_cursor_pix_dx          IMPORT
_cursor_pix_dy          IMPORT
_cursor_num_pix         IMPORT

; ---- map_row: map screen row A into slots 4-5, set cur_ptr -------------
; In: A = row (0-199), saved_block set. Trashes D. Keeps X, Y, U.
map_row
        STA     cur_row
        LDB     #BYTES_PER_ROW
        MUL                             ; D = row * 160 (< 32000)
        STD     tmp16
        LSRA                            ; block offset = D >> 13 = A >> 5
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    saved_block
        STA     MMU_SLOT4
        INCA
        STA     MMU_SLOT5
        LDD     tmp16
        ANDA    #$1F
        ADDD    #DATA_WINDOW
        STD     cur_ptr
        RTS

; ---- cursor_draw -------------------------------------------------------
; Stack after PSHS U,Y: 0-3 saved U,Y, 4 return, 7 screen_block,
; 8-9 x, 11 y, 13 colour.
_cursor_draw
        PSHS    U,Y
        JSR     save_window
        LDA     7,S
        STA     saved_block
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
        LDA     #$FF
        STA     cur_row
        CLR     num_saved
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

; ---- save_window / restore_window: data window slots 4-5 ----------------
save_window
        LDA     MMU_SLOT4
        ANDA    #$3F
        STA     win_save
        LDA     MMU_SLOT5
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
win_save        RMB     2
saved_row       RMB     MAX_SAVED
saved_col       RMB     MAX_SAVED
saved_val       RMB     MAX_SAVED

        ENDSECTION
