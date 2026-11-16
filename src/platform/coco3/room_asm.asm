; SPUTM-CoCo - room graphics (milestone M4)
;
; A room's picture is kept as 8-pixel strips: 128 rows of 4 bytes (two
; pixels a byte, left pixel in the high nibble), 512 bytes a strip, 16
; strips to an 8K block, from block BLK_ROOM_BITMAP. Its mask (1 bit a
; pixel, bit 7 leftmost) is kept column by column, 128 bytes an 8-pixel
; column, from block BLK_ROOM_MASK. The reference for both decoders is
; tools/coco3/roomgfx.py.
;
; C interface (see room.h):
;   uint16_t room_decode(uint8_t src_block, uint16_t src_off,
;                        uint8_t first_strip, uint8_t row0,
;                        uint16_t width, uint8_t height);
;       decode a SCUMM v2 RLE picture (a room's background or an object)
;       whose data starts src_off bytes into block src_block; `width`
;       pixels (a multiple of 8) from strip first_strip, `height` rows from
;       row row0. Rows past 127 and strips past 119 are decoded but not
;       stored (an object can hang off the play area). Returns the offset
;       just past the data (an object's mask follows its picture).
;   void room_decode_mask(uint8_t src_block, uint16_t src_off, uint8_t columns);
;   void room_blit(uint8_t camera, uint8_t screen_block, uint8_t screen_row,
;                  uint8_t show_mask);
;       copy 40 strips from strip `camera` to the screen, 128 rows from
;       pixel row screen_row (SCUMM_V3: room_blit_rows rows, 128 unless the
;       caller sets it, which a v3 room's top band does: 16)
;   void text_draw(uint8_t screen_block, uint8_t col, uint8_t row,
;                  const char *s, uint8_t fg, uint8_t bg);
;       8x8 text on the 40x25 character grid; stops at a NUL or column 40
;   uint16_t room_strip_sum(uint8_t strips);
;       sum of the first `strips` strips' bytes, mod 65536 (for tests)
;   void room_copy_strips(uint8_t src_block, uint8_t src_strip,
;                         uint8_t dst_block, uint8_t dst_strip, uint8_t count);
;       copy whole strips between strip bitmaps (each given by its first block)
;   void room_clear_strips(uint8_t block, uint8_t strip, uint8_t count);
;       fill strips with colour 0
;
; room_block is the first block of the strip bitmap that room_decode writes,
; room_blit reads and room_strip_sum adds up (BLK_ROOM_BITMAP until set);
; room_strips is how many strips it has (strips outside 0..room_strips-1
; are decoded but not stored). The engine points them at the room's own
; bitmap to decode a room, and at the composite (the 40 visible strips with
; objects drawn over them) to draw objects and show the screen.
;
; On a 6309 (cpu_is_6309, found at start-up), runs and strip copies are TFM
; block moves and the screen copy moves 32 bits at a time; on a 6809 the
; same routines use 6809 instructions only.
;
; Each routine borrows slots 1-2 and 4-6 and puts them back, leaving
; the caller's interrupt masks unchanged. The fixed IRQ preserves the
; actual code-window map around its banked sound call; sound preserves
; slots 4-6. Neither handler may call these non-reentrant graphics helpers.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

MMU_SLOT1       EQU     $FFA1
MMU_SLOT4       EQU     $FFA4
MMU_SLOT5       EQU     $FFA5
MMU_SLOT6       EQU     $FFA6
BLK_ROOM_BITMAP EQU     $0E
BLK_ROOM_MASK   EQU     $16
ROWS            EQU     128
ROOM_STRIPS     EQU     120             ; 960 pixels: the blocks reserved

        SECTION code

        IMPORT  _cpu_is_6309            ; platform.c: 1 on a 6309 (native mode)
        IMPORT  scr_open                ; actor_asm.asm: the screens
        IMPORT  scr_slide
        IMPORT  scr_xoff_of
        IMPORT  scr_col

_room_decode            EXPORT
_room_decode_begin      EXPORT
_room_decode_step       EXPORT
_room_decode_mask_begin EXPORT
_room_decode_mask_step  EXPORT
_room_decode_mask       EXPORT
_room_blit              EXPORT
_text_draw              EXPORT
_room_strip_sum         EXPORT
_room_copy_strips       EXPORT
_room_clear_strips      EXPORT
_room_block             EXPORT
        IFDEF   SCUMM_V3
_room_blit_rows         EXPORT
_text_transp            EXPORT
        ENDC
_room_strips            EXPORT
_room_ring              EXPORT
_room_rot               EXPORT
        IMPORT  _font_data

; save_map / restore_map: keep slots 1, 2, 4, 5 and 6 (also used by
; actor_asm.asm, as map_save_all / map_restore_all).
map_save_all            EXPORT
map_restore_all         EXPORT
map_save_all
; Preserve expansion-bank bits too: callers may have cache pages mapped.
save_map
        LDA     MMU_SLOT1
        STA     sv1
        LDA     MMU_SLOT1+1
        STA     sv2
        LDA     MMU_SLOT4
        STA     sv4
        LDA     MMU_SLOT5
        STA     sv5
        LDA     MMU_SLOT6
        STA     sv6
        RTS
map_restore_all
restore_map
        LDA     sv1
        STA     MMU_SLOT1
        LDA     sv2
        STA     MMU_SLOT1+1
        LDA     sv4
        STA     MMU_SLOT4
        LDA     sv5
        STA     MMU_SLOT5
        LDA     sv6
        STA     MMU_SLOT6
        RTS

; src_open: A = block, D' (src_off on the caller's stack, passed in X) ->
; maps the source into slots 5-6 and leaves X pointing at it.
src_open
        PSHS    X
        LDD     ,S                      ; offset
        LSRA                            ; offset >> 13 = A >> 5
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    src_base
        STA     src_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        PULS    D
        ANDA    #$1F
        ADDD    #$A000
        TFR     D,X
        RTS

; getb: next source byte in A; slides the window on at $C000.
getb
        LDA     ,X+
        CMPX    #$C000
        BHS     slide
        RTS
slide   PSHS    A
        LEAX    -$2000,X
        LDA     src_blk
        INCA
        STA     src_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        PULS    A,PC

; src_tell: offset of X from the start block, in D.
src_tell
        LDA     src_blk
        SUBA    src_base
        LSLA
        LSLA
        LSLA
        LSLA
        LSLA
        CLRB
        PSHS    D
        TFR     X,D
        SUBD    #$A000
        ADDD    ,S++
        RTS

; ---- room_decode(src_block, src_off, first_strip, row0, width, height) ----
; Stack after PSHS Y,U and PSHS CC: 0 CC, 1-4 Y,U, 5-6 return,
; 8 src_block, 9-10 src_off, 12 first_strip, 14 row0, 15-16 width,
; 18 height.
_room_decode
        PSHS    Y,U
        PSHS    CC
        CLR     progressive             ; legacy/object call: finish in one go
        BRA     rd_start
_room_decode_begin
        PSHS    Y,U
        PSHS    CC
        LDA     #1
        STA     progressive
rd_start
        LBSR     save_map
        LDA     8,S
        STA     src_base
        LDA     12,S
        STA     strip
        LDA     14,S
        STA     row0
        LDA     18,S
        STA     height
        LDB     #ROWS                   ; rows kept: those inside the 128
        SUBB    row0
        CMPB    height
        BLS     rd_vis
        LDB     height
rd_vis  STB     visible
        LDD     15,S
        LSRA                            ; columns / 2 = pairs
        RORB
        STD     pairs
        TST     height
        BNE     rd_size
        CLR     pairs
        CLR     pairs+1
rd_size
        CLR     pair_in
        CLR     run
        CLR     keep
        CLR     colour
        LDX     #bufB                   ; nothing to the left yet
        LDB     #ROWS
rd_clr  CLR     ,X+
        DECB
        BNE     rd_clr
        LDX     9,S
        LDA     src_base
        LBSR     src_open
        TST     progressive
        BEQ     rd_ready
        STX     resume_x
        LBSR    restore_map
        PULS    CC
        PULS    Y,U,PC
rd_ready
        LDD     pairs
        LBEQ    rd_done
        BRA     rd_pair

; One step consumes at most quota pairs (two full pixel columns each).
; All decoder state, including the previous column and unfinished run,
; stays live. No room/actor/text decoder may run until this job finishes.
; Stack: 0 CC, 1-4 Y,U, 5-6 return, 8 quota (0 means 1).
_room_decode_step
        PSHS    Y,U
        PSHS    CC
        LBSR    save_map
        LDD     pairs
        LBEQ    rd_step_done
        LDA     8,S
        BNE     rd_quota
        INCA
rd_quota
        STA     quota
        LDA     src_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        LDX     resume_x
rd_pair
        LDU     #bufA                   ; left column: bufB
        LDY     #bufB
        LBSR     decode_col
        LDU     #bufB                   ; right column: bufA
        LDY     #bufA
        LBSR     decode_col
        LDA     strip                   ; outside the bitmap: decode only
        LBMI    rd_skip                 ; (left of strip 0: an object at the
        CMPA    _room_strips            ;  screen's left edge)
        LBHS    rd_skip
        LDB     visible
        LBEQ    rd_skip
        ; combine into the strip
        STX     src_ptr
        LDA     strip                   ; a ring of strips: from _room_rot
        LDB     _room_ring
        BEQ     rd_nr
        ADDA    _room_rot
        CMPA    _room_ring
        BLO     rd_nr
        SUBA    _room_ring
rd_nr   STA     estrip
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    _room_block
        STA     MMU_SLOT4
        LDA     estrip
        ANDA    #$0F
        LSLA                            ; *512 = A*2 in the high byte
        CLRB
        ADDB    pair_in
        PSHS    D
        LDB     row0
        CLRA
        LSLB                            ; row0 * 4
        ROLA
        LSLB
        ROLA
        ADDD    ,S++
        ADDD    #$8000
        TFR     D,X
        LDY     #bufA
        LDU     #bufB
        LDB     visible
        BITB    #3                      ; four rows a turn when it divides
        BNE     rd_comb
        LSRB
        LSRB
rd_c4   LDA     ,Y+
        LSLA
        LSLA
        LSLA
        LSLA
        ORA     ,U+
        STA     ,X
        LDA     ,Y+
        LSLA
        LSLA
        LSLA
        LSLA
        ORA     ,U+
        STA     4,X
        LDA     ,Y+
        LSLA
        LSLA
        LSLA
        LSLA
        ORA     ,U+
        STA     8,X
        LDA     ,Y+
        LSLA
        LSLA
        LSLA
        LSLA
        ORA     ,U+
        STA     12,X
        LEAX    16,X
        DECB
        BNE     rd_c4
        BRA     rd_cdone
rd_comb LDA     ,Y+
        LSLA
        LSLA
        LSLA
        LSLA
        ORA     ,U+
        STA     ,X
        LEAX    4,X
        DECB
        BNE     rd_comb
rd_cdone
        LDX     src_ptr
rd_skip LDA     pair_in
        INCA
        CMPA    #4
        BLO     rd_same
        INC     strip
        CLRA
rd_same STA     pair_in
        LDD     pairs
        SUBD    #1
        STD     pairs
        BEQ     rd_done
        TST     progressive
        LBEQ    rd_pair
        DEC     quota
        LBNE    rd_pair
        STX     resume_x
        LDD     #1                      ; more work remains
        BRA     rd_step_return
rd_done
        TST     progressive
        BNE     rd_step_done
        LBSR    src_tell                ; legacy return: source end offset
        BRA     rd_step_return
rd_step_done
        CLRA
        CLRB                            ; progressive return: job complete
rd_step_return
        PSHS    D
        LBSR    restore_map
        PULS    D
        PULS    CC
        PULS    Y,U,PC

; decode_col: one column of `height` colours into U, Y = the column to its
; left (for copy runs); X = source.
decode_col
        LDA     height
        STA     left
dc_loop
        LDB     run
        BNE     dc_have
        LBSR    getb
        TSTA
        BMI     dc_keep
        TFR     A,B
        ANDA    #$0F
        STA     colour
        CLR     keep
        LSRB
        LSRB
        LSRB
        LSRB
        BRA     dc_len
dc_keep ANDA    #$7F
        IFDEF   SCUMM_V3
        CMPA    #$7F                    ; $FF: a dither run (v3 pictures,
        LBEQ    dc_dither               ;  v3gfx.py), copies stop at 126
        ENDC
        TFR     A,B
        LDA     #1
        STA     keep
dc_len  TSTB
        BNE     dc_have
        LBSR    getb
        TFR     A,B
dc_have
        STB     run                     ; the whole run still to come
        BEQ     dc_all                  ; 0: 256 (the original's counter wraps)
        CMPB    left                    ; n = min(run, rows left)
        BLS     dc_n
dc_all  LDB     left
dc_n    STB     n
        LDA     run
        SUBA    n
        STA     run
        LDA     left
        SUBA    n
        STA     left
        LDA     keep
        IFDEF   SCUMM_V3
        CMPA    #2
        LBEQ    dc_altfill
        ENDC
        BNE     dc_copy
        LDB     n                       ; skip the column to the left
        CLRA                            ; (n can be 128: unsigned)
        LEAY    D,Y
        TST     _cpu_is_6309            ; 6309 code on a 6309
        LBEQ    cpu9_1
        CMPB    #8                      ; long runs: a block fill
        BLO     dc_fsh_h
        CLRE                            ; W = n
        TFR     B,F
        PSHS    X
        LDX     #colour
        TFM     X,U+
        PULS    X
        BRA     dc_next
dc_fsh_h
cpu9_1
        LDA     colour
dc_fill STA     ,U+
        DECB
        BNE     dc_fill
        BRA     dc_next
dc_copy LDB     n
        TST     _cpu_is_6309            ; 6309 code on a 6309
        LBEQ    cpu9_2
        CLRE                            ; copy run: a block move
        TFR     B,F
        TFM     Y+,U+
        LBRA    cpuend_2
cpu9_2
        CLRA                            ; end of the copy in this column
        PSHS    U
        ADDD    ,S++
        STD     cp_end
        LDB     n
        LSRB                            ; odd length: one byte first
        BCC     dc_cp2
        LDA     ,Y+
        STA     ,U+
        CMPU    cp_end
        BEQ     cpuend_2
dc_cp2  LDD     ,Y++                    ; two bytes a turn (the two buffers
        STD     ,U++                    ;  never overlap)
        CMPU    cp_end
        BNE     dc_cp2
cpuend_2
dc_next TST     left
        LBNE    dc_loop
        RTS

        IFDEF   SCUMM_V3
; A dither run: $FF, two colours (high nibble first), a length (0: 256); the
; pixels alternate between them, the phase kept from column to column.
dc_dither
        LBSR    getb
        STA     altpair
        LBSR    getb
        TFR     A,B
        CLR     altph
        LDA     #2
        STA     keep
        LBRA    dc_have
dc_altfill
        LDB     n                       ; skip the column to the left
        CLRA
        LEAY    D,Y
        LDB     n
dc_al   LDA     altpair
        TST     altph
        BNE     dc_alo
        LSRA
        LSRA
        LSRA
        LSRA
        BRA     dc_ast
dc_alo  ANDA    #$0F
dc_ast  STA     ,U+
        COM     altph
        DECB
        BNE     dc_al
        LBRA    dc_next
        ENDC

; ---- room_decode_mask(src_block, src_off, columns) ---------------------------
; Stack: 0 CC, 1-4 Y,U, 5-6 return, 8 src_block, 9-10 src_off, 12 columns.
_room_decode_mask
        PSHS    Y,U
        PSHS    CC
        CLR     progressive
        BRA     dm_start
_room_decode_mask_begin
        PSHS    Y,U
        PSHS    CC
        LDA     #1
        STA     progressive
dm_start
        LBSR    save_map
        LDA     8,S
        STA     src_base
        LDA     12,S                    ; bytes = columns * 128
        CLRB
        LSRA
        RORB
        STD     mleft
        LDA     #BLK_ROOM_MASK
        STA     mblk
        STA     MMU_SLOT4
        LDU     #$8000
        LDX     9,S
        LDA     src_base
        LBSR    src_open
        TST     progressive
        BEQ     dm_ready
        STX     resume_x
        STU     resume_u
        LBSR    restore_map
        PULS    CC
        PULS    Y,U,PC
dm_ready
        LDD     mleft
        LBEQ    dm_done
        BRA     dm_loop

; A mask run emits at most 127 bytes. Only yield after its literal/repeat
; bytes are consumed, so no mask-run state needs reconstructing on resume.
_room_decode_mask_step
        PSHS    Y,U
        PSHS    CC
        LBSR    save_map
        LDD     mleft
        LBEQ    rd_step_done
        LDA     8,S
        BNE     dm_quota
        INCA
dm_quota
        STA     quota
        LDA     src_blk
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        LDA     mblk
        STA     MMU_SLOT4
        LDX     resume_x
        LDU     resume_u
dm_loop
        LBSR    getb
        TFR     A,B
        ANDB    #$7F
        STB     n
        BEQ     dm_next
        TSTA
        BPL     dm_lit
        LBSR    getb
        STA     colour
dm_rep  LDA     colour
        LBSR     dm_put
        BEQ     dm_done
        DEC     n
        BNE     dm_rep
        BRA     dm_next
dm_lit  LBSR    getb
        LBSR     dm_put
        BEQ     dm_done
        DEC     n
        BNE     dm_lit
dm_next
        TST     progressive
        BEQ     dm_loop
        DEC     quota
        BNE     dm_loop
        STX     resume_x
        STU     resume_u
        LDD     #1
        LBRA    rd_step_return
dm_done
        LBRA    rd_step_done
; dm_put: store A, Z set when the mask is complete
dm_put
        STA     ,U+
        CMPU    #$A000
        BLO     dp_ok
        LDU     #$8000
        INC     mblk
        LDA     mblk
        STA     MMU_SLOT4
dp_ok   LDD     mleft
        SUBD    #1
        STD     mleft
        RTS

; ---- room_blit(camera, screen_block, screen_row, show_mask) -----------------
; Stack: 0 CC, 1-4 Y,U, 5-6 return, 8 camera, 10 screen_block,
; 12 screen_row, 14 show_mask.
_room_blit
        PSHS    Y,U
        PSHS    CC
        LBSR    save_map
        LDA     8,S
        STA     strip
        CLR     scr_col
        LDA     #40
        STA     n
bl_loop
        LDA     10,S                    ; this strip's screen column
        LDB     12,S
        LBSR    scr_open
        TST     14,S
        BNE     bm_strip
        LDA     strip
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    _room_block
        STA     MMU_SLOT1
        LDA     strip
        ANDA    #$0F
        LSLA
        CLRB
        ADDD    #$2000
        TFR     D,U
        TST     _cpu_is_6309            ; 6309 code on a 6309
        LBEQ    cpu9_3
        IFDEF   SCUMM_V3
        CLRA                            ; rows to draw (a v3 band: 16)
        LDB     _room_blit_rows
        TFR     D,Y
        ELSE
        LDY     #ROWS                   ; (Q is D:W, so the count is in Y)
        ENDC
bl_row_h  LDQ     ,U
        STQ     ,X
        LEAU    4,U
        LEAX    256,X
        CMPX    #$E000
        BLO     bl_hk
        LBSR    scr_slide
bl_hk   LEAY    -1,Y
        BNE     bl_row_h
        LBRA    cpuend_3
cpu9_3
        IFDEF   SCUMM_V3
        LDB     _room_blit_rows
        ELSE
        LDB     #ROWS
        ENDC
bl_row  LDY     ,U++
        STY     ,X
        LDY     ,U++
        STY     2,X
        LEAX    256,X
        CMPX    #$E000
        BLO     bl_k
        LBSR    scr_slide
bl_k    DECB
        BNE     bl_row
cpuend_3
        LDA     scr_col
        ADDA    #4
        STA     scr_col
        INC     strip
        DEC     n
        BNE     bl_loop
        LBRA    bl_out
bm_strip                                ; mask: set bits white, others black
        LDA     strip                   ; strip * 128 -> block, offset
        CLRB
        LSRA
        RORB
        PSHS    D
        LSRA
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    #BLK_ROOM_MASK
        STA     MMU_SLOT1
        PULS    D
        ANDA    #$1F
        ADDD    #$2000
        TFR     D,U
        LDY     #mask_pix
        LDB     #ROWS
        STB     left
bm_row  LDB     ,U+
        PSHS    B
        LSRB
        LSRB
        LSRB
        LSRB
        LSLB
        LDD     B,Y
        STD     ,X
        PULS    B
        ANDB    #$0F
        LSLB
        LDD     B,Y
        STD     2,X
        LEAX    256,X
        CMPX    #$E000
        BLO     bm_k
        LBSR    scr_slide
bm_k    DEC     left
        BNE     bm_row
        BRA     cpuend_3
bl_out  LBSR    restore_map
        PULS    CC
        PULS    Y,U,PC

; four mask bits -> four pixels (colour 15 for a set bit)
mask_pix
        FDB     $0000,$000F,$00F0,$00FF,$0F00,$0F0F,$0FF0,$0FFF
        FDB     $F000,$F00F,$F0F0,$F0FF,$FF00,$FF0F,$FFF0,$FFFF

; ---- text_draw(screen_block, col, row, s, fg, bg) ---------------------------
; Stack: 0 CC, 1-4 Y,U, 5-6 return, 8 screen_block, 10 col, 12 row,
; 13-14 s, 16 fg, 18 bg.
_text_draw
        PSHS    Y,U
        PSHS    CC
        LBSR    save_map
        ; nibble table: four pixels for each 4-bit glyph pattern; kept
        ; while the colours stay the same (most text is one colour)
        LDA     16,S                    ; fg
        LDB     18,S                    ; bg
        CMPD    nib_key
        LBEQ    td_tabok
        STD     nib_key
        LDY     #nib_tab
        CLRB
td_tab  PSHS    B
        CLR     tmp
        CLR     tmp+1
        LDA     #4                      ; pixel count
        STA     n
        LDA     ,S                      ; pattern
        LSLA                            ; pattern bits to the top
        LSLA
        LSLA
        LSLA
        STA     pat
td_px   LDD     tmp                     ; shift in one pixel (4 bits)
        LSLB
        ROLA
        LSLB
        ROLA
        LSLB
        ROLA
        LSLB
        ROLA
        STD     tmp
        LDA     pat
        LSLA
        STA     pat
        LDA     19,S                    ; bg (stack moved by the PSHS B)
        BCC     td_bg
        LDA     17,S                    ; fg
td_bg   ANDA    #$0F
        ORA     tmp+1
        STA     tmp+1
        DEC     n
        BNE     td_px
        LDD     tmp
        STD     ,Y++
        PULS    B
        INCB
        CMPB    #16
        BLO     td_tab
td_tabok
        ; destination: row * 8 * 256 + col * 4 + the screen's offset
        LDA     8,S
        LBSR    scr_xoff_of
        STB     tmp
        LDB     10,S
        LSLB
        LSLB
        ADDB    tmp
        LDA     12,S
        LSLA
        LSLA
        LSLA
        STD     dst_ptr
        LDU     13,S
        LDA     10,S
        CMPA    #40
        LBHS    td_out
        STA     n                       ; column
td_char
        LDB     ,U+
        LBEQ    td_out
        CMPB    #$FC
        BLO     td_asc
        SUBB    #$E0                    ; $FC-$FF -> $1C-$1F
td_asc  ANDB    #$7F
        CLRA
        LSLB
        ROLA
        LSLB
        ROLA
        LSLB
        ROLA
        ADDD    #_font_data
        STD     src_ptr
        ; map the two screen blocks holding this cell
        LDA     dst_ptr
        LSRA
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    8,S
        STA     MMU_SLOT4
        INCA
        STA     MMU_SLOT5
        LDD     dst_ptr
        ANDA    #$1F
        ADDD    #$8000
        TFR     D,X
        LDY     src_ptr
        LDA     #8
        STA     left
td_line LDB     ,Y+
        IFDEF   SCUMM_V3
        TST     _text_transp
        BEQ     td_opaque
        LBSR    td_merge
        BRA     td_next
td_opaque
        ENDC
        PSHS    B,U
        LDU     #nib_tab
        LSRB
        LSRB
        LSRB
        LSRB
        LSLB
        LDD     B,U
        STD     ,X
        LDB     ,S
        ANDB    #$0F
        LSLB
        LDD     B,U
        STD     2,X
        PULS    B,U
td_next LEAX    256,X
        DEC     left
        BNE     td_line
        LDD     dst_ptr
        ADDD    #4
        STD     dst_ptr
        INC     n
        LDA     n
        CMPA    #40
        BLO     td_char
td_out  LBSR    restore_map
        PULS    CC
        PULS    Y,U,PC

        IFDEF   SCUMM_V3
; One glyph row over what is on the screen: B = the 8 glyph bits, X = the 4
; screen bytes. Where a bit is set the pixel is the colour (nib_tab, built
; with a black background so the other pixels are 0), elsewhere the screen
; stays. Keeps X, Y, U.
td_merge
        PSHS    B,U
        LDU     #mask_pix
        LSRB
        LSRB
        LSRB
        LSRB
        LSLB
        LDD     B,U                     ; the left four pixels' mask
        COMA
        COMB
        ANDA    ,X
        ANDB    1,X
        STD     tl_scr
        LDB     ,S
        LSRB
        LSRB
        LSRB
        LSRB
        LSLB
        LDU     #nib_tab
        LDD     B,U
        ORA     tl_scr
        ORB     tl_scr+1
        STD     ,X
        LDB     ,S                      ; the right four
        ANDB    #$0F
        LSLB
        LDU     #mask_pix
        LDD     B,U
        COMA
        COMB
        ANDA    2,X
        ANDB    3,X
        STD     tl_scr
        LDB     ,S
        ANDB    #$0F
        LSLB
        LDU     #nib_tab
        LDD     B,U
        ORA     tl_scr
        ORB     tl_scr+1
        STD     2,X
        PULS    B,U,PC
        ENDC

; ---- room_strip_sum(strips) ---------------------------------------------------
; Stack: 0 CC, 1-4 Y,U, 5-6 return, 8 strips.
_room_strip_sum
        PSHS    Y,U
        PSHS    CC
        LBSR    save_map
        LDA     8,S
        STA     n
        CLR     strip
        LDY     #0
ss_strip
        LDA     strip
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    _room_block
        STA     MMU_SLOT1
        LDA     strip
        ANDA    #$0F
        LSLA
        CLRB
        ADDD    #$2000
        TFR     D,X
        LEAU    512,X
        STU     src_ptr
ss_byte LDB     ,X+
        CLRA
        LEAY    D,Y
        CMPX    src_ptr
        BNE     ss_byte
        INC     strip
        DEC     n
        BNE     ss_strip
        LBSR    restore_map
        TFR     Y,D
        PULS    CC
        PULS    Y,U,PC

; ---- room_copy_strips(src_block, src_strip, dst_block, dst_strip, count) ------
; Stack: 0 CC, 1-4 Y,U, 5-6 return, 8 src_block, 10 src_strip, 12 dst_block,
; 14 dst_strip, 16 count.
_room_copy_strips
        PSHS    Y,U
        PSHS    CC
        LBSR    save_map
        LDA     16,S
        BEQ     cs_out
        STA     n
cs_strip
        LDA     10,S                    ; source strip -> slot 4
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    8,S
        STA     MMU_SLOT4
        LDA     10,S
        ANDA    #$0F
        LSLA
        CLRB
        ADDD    #$8000
        TFR     D,X
        LDA     14,S                    ; destination strip -> slot 5
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    12,S
        STA     MMU_SLOT5
        LDA     14,S
        ANDA    #$0F
        LSLA
        CLRB
        ADDD    #$A000
        TFR     D,U
        TST     _cpu_is_6309            ; 6309 code on a 6309
        LBEQ    cpu9_4
        LDW     #512                    ; a block move
        TFM     X+,U+
        LBRA    cpuend_4
cpu9_4
        LDB     #64                     ; 512 bytes, 8 a turn
cs_loop LDY     ,X++
        STY     ,U++
        LDY     ,X++
        STY     ,U++
        LDY     ,X++
        STY     ,U++
        LDY     ,X++
        STY     ,U++
        DECB
        BNE     cs_loop
cpuend_4
        INC     10,S
        INC     14,S
        DEC     n
        BNE     cs_strip
cs_out  LBSR    restore_map
        PULS    CC
        PULS    Y,U,PC

; ---- room_clear_strips(block, strip, count) -----------------------------------
; Stack: 0 CC, 1-4 Y,U, 5-6 return, 8 block, 10 strip, 12 count.
_room_clear_strips
        PSHS    Y,U
        PSHS    CC
        LBSR    save_map
        LDA     12,S
        BEQ     cl_out
        STA     n
cl_strip
        LDA     10,S
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    8,S
        STA     MMU_SLOT4
        LDA     10,S
        ANDA    #$0F
        LSLA
        CLRB
        ADDD    #$8000
        TFR     D,X
        TST     _cpu_is_6309            ; 6309 code on a 6309
        LBEQ    cpu9_5
        LDY     #zero_byte              ; a block fill from a zero
        LDW     #512
        TFM     Y,X+
        LBRA    cpuend_5
cpu9_5
        LDY     #0
        LDB     #64
cl_loop STY     ,X++
        STY     ,X++
        STY     ,X++
        STY     ,X++
        DECB
        BNE     cl_loop
cpuend_5
        INC     10,S
        DEC     n
        BNE     cl_strip
cl_out  LBSR    restore_map
        PULS    CC
        PULS    Y,U,PC

        ENDSECTION

        SECTION rwdata
_room_block     FCB     BLK_ROOM_BITMAP
        IFDEF   SCUMM_V3
_room_blit_rows FCB     ROWS            ; room_blit's row count (a band: 16)
_text_transp    FCB     0               ; text_draw leaves the background pixels alone
        ENDC
_room_strips    FCB     ROOM_STRIPS
_room_ring      FCB     0               ; 0, or the strips of a ring (the
_room_rot       FCB     0               ;  composite) and where strip 0 is
zero_byte       FCB     0
        ENDSECTION

        SECTION bss
progressive     RMB     1
quota           RMB     1
resume_x        RMB     2
resume_u        RMB     2
sv1             RMB     1
sv2             RMB     1
sv4             RMB     1
sv5             RMB     1
sv6             RMB     1
src_base        RMB     1
src_blk         RMB     1
src_ptr         RMB     2
dst_ptr         RMB     2
strip           RMB     1
row0            RMB     1
height          RMB     1
visible         RMB     1
pairs           RMB     2
pair_in         RMB     1
run             RMB     1
keep            RMB     1
        IFDEF   SCUMM_V3
altpair         RMB     1
altph           RMB     1
        ENDC
colour          RMB     1
left            RMB     1
        IFDEF   SCUMM_V3
tl_scr          RMB     2               ; a transparent glyph row's screen part
        ENDC
n               RMB     1
mleft           RMB     2
mblk            RMB     1
tmp             RMB     2
pat             RMB     1
nib_tab         RMB     32
bufA            RMB     ROWS
bufB            RMB     ROWS
nib_key         RMB     2               ; fg, bg the table was built for
cp_end          RMB     2
estrip          RMB     1
        ENDSECTION



