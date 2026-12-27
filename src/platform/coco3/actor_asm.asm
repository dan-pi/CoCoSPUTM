; SPUTM-CoCo - actor drawing (milestone M6)
;
; MEGASPUTM draws each actor into a canvas of characters that the MEGA65
; overlays on the screen in hardware. Here an actor's canvas is a byte per
; pixel, column by column (canvas_h bytes a column), in BLK_ACTOR_WORK:
; bit 4 set = opaque, bits 0-3 the colour (after the actor's palette); 0 =
; transparent. gfx_coco.c builds the canvases and puts them on the screen
; over the composite of background and objects (BLK_OBJECT_CACHE).
;
; The view mask is the mask of the 40 visible strips: 128 bytes per
; 8-pixel column, bit 7 leftmost, in block BLK_VIEW_MASK. It is the room's
; mask with each drawn object's mask in place over the object.
;
; C interface (see actor.h):
;   void canvas_clear(uint16_t off, uint16_t len);
;   void actor_cel(uint16_t canvas_off, uint8_t canvas_h, uint8_t x, uint8_t y,
;                  const uint8_t *cel, uint8_t mirror, const uint8_t *remap);
;       decode a costume cel (big-endian header: width, height, 4 more
;       words; then RLE: colour in the high nibble, run in the low, run 0 =
;       the next byte, 0 there = 256) into the canvas at column x, row y;
;       mirrored, the first column goes at x + width - 1 and on leftwards.
;       Colour 0 is transparent; others become remap[colour] | $10.
;   void actor_mask(uint16_t canvas_off, uint8_t w, uint8_t h, int16_t sx, int16_t sy);
;       clear every canvas pixel whose screen pixel (sx + column,
;       sy + row; play-area rows 0-127) is set in the view mask
;   void actor_put(uint16_t canvas_off, uint8_t w, uint8_t h, int16_t sx,
;                  int16_t sy, uint8_t screen_block);
;       draw the canvas's opaque pixels on the screen at play-area position
;       sx, sy, clipped to 320 x 128
;   void comp_restore(uint8_t strip0, uint8_t strips, uint8_t row0,
;                     uint8_t rows, uint8_t screen_block);
;       copy strips strip0.. rows row0.. of the composite to the screen
;   void view_mask_copy(uint8_t left, uint8_t first, uint8_t count);
;       view mask columns first.. (count of them, 1-40) = the room mask's
;       columns left+first..
;   uint16_t view_mask_object(uint8_t src_block, uint16_t src_off,
;                             uint8_t col0, uint8_t row0, uint8_t cols,
;                             uint8_t rows);
;       decode an object's mask (byte RLE, column by column, `rows` bytes a
;       column) into the view mask at column col0 (columns wrap at 256, so
;       a negative column is off to the left; only 0-39 are stored) and row
;       row0 (rows past 127 are not stored); returns the offset after it
;
; On a 6309 (cpu_is_6309) the copies and fills are TFM block moves and
; 32-bit loads; on a 6809, 6809 instructions only.
;
; All borrow slots 1-2 (canvas) and 4-6 and put them back; they live in
; fixed memory and leave the caller's interrupt masks unchanged. The IRQ
; preserves the actual slots 1-2 around its sound thunk, and sound puts
; slots 4-6 back. IRQ/FIRQ must not call these non-reentrant helpers.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

MMU_SLOT1       EQU     $FFA1
MMU_SLOT2       EQU     $FFA2
MMU_SLOT4       EQU     $FFA4
MMU_SLOT5       EQU     $FFA5
MMU_SLOT6       EQU     $FFA6
BLK_SCREEN_A    EQU     $00             ; memmap.h (screen B: $07)
BLK_ROOM_MASK   EQU     $16
BLK_COMP        EQU     $2A             ; BLK_OBJECT_CACHE: 40 strips
BLK_VIEW_MASK   EQU     $06             ; screen A's last block, from VM_OFF
VM_OFF          EQU     $0800
COMP_RING       EQU     48              ; composite strips: a ring of 3 blocks
BLK_ACTOR_WORK  EQU     $2D             ; 2 blocks: canvases
CANVAS          EQU     $2000           ; canvases in slots 1-2
ROWS            EQU     128
VIEW_COLS       EQU     40
SCREEN_ROW0     EQU     16              ; play area's first screen row

        SECTION code
        IFDEF   SPLIT_SCROLL
        IMPORT  _split_row0
        IMPORT  _split_rows
        ENDC

        IMPORT  _cpu_is_6309
        IMPORT  map_save_all            ; room_asm.asm: slots 1, 2, 4-6
        IMPORT  map_restore_all            ; platform.c: 1 on a 6309 (native mode)

_canvas_clear           EXPORT
        IFDEF   GAME_LOOM
        IMPORT  _canvas_first
        ENDC
        IFDEF   C64_ACTORS
_c64_half               EXPORT
        ENDC
        IFDEF   POSE_CACHE
_pose_copy              EXPORT
        IMPORT  _fastcopy
        ENDC
_actor_cel              EXPORT
        IFNDEF  SCUMM_V3_FH_LIVE
_actor_mask             EXPORT
        ENDC
_actor_put              EXPORT
        IFDEF   SCUMM_V3_FH_PROTOTYPE
_actor_put_fullheight   EXPORT
        ENDC
_comp_restore           EXPORT
_screen_clear           EXPORT
        IFNDEF  SCUMM_V3_FH_LIVE
_view_mask_copy         EXPORT
        ENDC
        IFNDEF  SCUMM_V3_FH_LIVE
_view_mask_object       EXPORT
        ENDC
_scr_xoff_a             EXPORT
_scr_xoff_b             EXPORT
_comp_rot               EXPORT
scr_open                EXPORT
scr_open_line           EXPORT
scr_slide               EXPORT
scr_xoff_of             EXPORT
        IFDEF   SPLIT_SCROLL
scr_xoff_row            EXPORT
        ENDC
scr_col                 EXPORT

; ---- map helpers (saving and restoring: room_asm.asm) ---------------------
map_canvas
        IFDEF   GAME_LOOM
        LDA     _canvas_first           ; (gfx.h)
        ELSE
        LDA     #BLK_ACTOR_WORK
        ENDC
        STA     MMU_SLOT1
        INCA
        STA     MMU_SLOT2
        RTS
;; ---- the screens ----------------------------------------------------------
; A screen is 200 rows of 256 bytes (the GIME's 512-pixel virtual line); 160
; of them show, from the screen's horizontal offset (_scr_xoff_a/b, bytes,
; set by gfx_coco.c). Everything drawn goes at that offset, so a column here
; is a byte of what shows (0-159).
;
; scr_xoff_of: A = screen block -> B = its offset (A kept).
        IFDEF   SPLIT_SCROLL
; scr_xoff_row: the same for screen row B: text rows are not offset.
scr_xoff_row
        SUBB    _split_row0
        CMPB    _split_rows
        BLO     scr_xoff_of
        CLRB
        RTS
        ENDC
scr_xoff_of
        CMPA    #BLK_SCREEN_A
        BNE     sx_b
        LDB     _scr_xoff_a
        RTS
sx_b    LDB     _scr_xoff_b
        RTS
; scr_open: A = screen block, B = row (0-199), scr_col = column -> maps the
; row's block and the two after it into slots 4-6, X = the byte. Rows go on
; with LEAX 256,X; at $E000, scr_slide moves the window on a block.
; scr_open_line: the same for the start of the row's 256 bytes (offset 0).
scr_open
        PSHS    B
        IFDEF   SPLIT_SCROLL
        BSR     scr_xoff_row
        ELSE
        BSR     scr_xoff_of
        ENDC
so_pic
        ENDC
        BSR     scr_xoff_of
so_add
        ADDB    scr_col
        BRA     so_go
scr_open_line
        PSHS    B
        CLRB
so_go   STB     scr_lo
        LDB     ,S
        LSRB
        LSRB
        LSRB
        LSRB
        LSRB
        PSHS    A
        ADDB    ,S+
        STB     scr_cur
        STB     MMU_SLOT4
        INCB
        STB     MMU_SLOT5
        INCB
        STB     MMU_SLOT6
        PULS    A                       ; row
        ANDA    #$1F
        ADDA    #$80
        LDB     scr_lo
        TFR     D,X
        RTS
scr_slide
        LEAX    -$2000,X
        PSHS    A
        LDA     scr_cur
        INCA
        STA     scr_cur
        STA     MMU_SLOT4
        INCA
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        PULS    A,PC

        IFDEF   POSE_CACHE
; ---- pose_copy(canvas_off, off, block, len, store) --------------------------
; Between the canvas and a block past 512K (slot 4). The IRQ puts back 6-bit
; block numbers, so it is masked for each piece. The working values are on
; the stack (Monkey Island has no fixed data to spare).
; Stack: 0 canvas, 2 far, 4 left, 6 piece, 8 CC, 9-12 Y,U, 13-14 return,
; 15 canvas_off, 17 off, 20 block, 21 len, 24 store.
_pose_copy
        PSHS    Y,U
        PSHS    CC
        LEAS    -8,S
        LBSR    map_save_all
        LBSR    map_canvas
        LDD     15,S
        ADDD    #CANVAS
        STD     ,S
        LDD     17,S
        ADDD    #$8000
        STD     2,S
        LDD     21,S
        STD     4,S
pc_loop LDD     4,S
        BEQ     pc_done
        CMPD    #64
        BLS     pc_size
        LDD     #64
pc_size STD     6,S
        ORCC    #$10
        LDA     20,S
        STA     MMU_SLOT4
        TST     24,S
        BEQ     pc_load
        LDX     ,S
        LDY     2,S
        BRA     pc_go
pc_load LDX     2,S
        LDY     ,S
pc_go   LDD     6,S
        PSHS    D                       ; n
        PSHS    X                       ; source
        PSHS    Y                       ; destination
        LBSR    _fastcopy
        LEAS    6,S
        LDA     8,S
        TFR     A,CC                    ; the caller's masks: let the IRQ in
        LDD     ,S
        ADDD    6,S
        STD     ,S
        LDD     2,S
        ADDD    6,S
        STD     2,S
        LDD     4,S
        SUBD    6,S
        STD     4,S
        BRA     pc_loop
pc_done LBSR    map_restore_all
        LEAS    8,S
        PULS    CC
        PULS    Y,U,PC
        ENDC

; ---- canvas_clear(off, len) ------------------------------------------------
; Stack: 0 CC, 1-4 Y,U, 5-6 return, 7-8 off, 9-10 len.
_canvas_clear
        PSHS    Y,U
        PSHS    CC
        LBSR    map_save_all
        LBSR    map_canvas
        LDX     7,S
        LEAX    CANVAS,X
        LDY     9,S
        BEQ     cc_out
        TST     _cpu_is_6309            ; 6309 code on a 6309
        LBEQ    cpu9_6
        LDW     9,S                     ; a block fill from a zero
        LDY     #zero_byte
        TFM     Y,X+
        LBRA    cpuend_6
cpu9_6
        TFR     Y,D                     ; from the end, PSHU storing 4 zeros at once
        LEAU    D,X
        ANDB    #3                      ; the odd bytes first
        BEQ     cc_q
cc_r    CLR     ,-U
        DECB
        BNE     cc_r
cc_q    TFR     Y,D
        LSRA
        RORB
        LSRA
        RORB                            ; D = length / 4
        TFR     D,Y
        BEQ     cpuend_6
        LDD     #0
        LDX     #0
cc_w    PSHU    A,B,X
        LEAY    -1,Y
        BNE     cc_w
cpuend_6
cc_out  LBSR    map_restore_all
        PULS    CC
        PULS    Y,U,PC

; ---- actor_cel(canvas_off, canvas_h, x, y, cel, mirror, remap) -------------
; Stack: 0 CC, 1-4 Y,U, 5-6 return, 7-8 canvas_off, 10 canvas_h, 12 x,
; 14 y, 15-16 cel, 18 mirror, 19-20 remap.
_actor_cel
        PSHS    Y,U
        PSHS    CC
        LBSR    map_save_all
        LBSR    map_canvas
        LDX     15,S                    ; cel header
        LDA     1,X                     ; width (low byte)
        STA     cols
        LBEQ    ac_out
        LDA     3,X                     ; height
        STA     cel_h
        LBEQ    ac_out
        LEAX    12,X                    ; RLE data
        LDA     10,S
        STA     can_h
        ; first column: x (or x + width - 1 mirrored)
        LDB     12,S
        TST     18,S
        BEQ     ac_nm
        ADDB    cols
        DECB
ac_nm   LDA     can_h
        MUL                             ; column * canvas_h
        ADDD    7,S
        ADDB    14,S                    ; + y
        ADCA    #0
        ADDD    #CANVAS
        STD     colptr
        LDD     #0                      ; column step: +h or -h
        ADDB    can_h
        TST     18,S
        BEQ     ac_step
        NEGA                            ; D = -h
        NEGB
        SBCA    #0
ac_step STD     colstep
        LDU     19,S                    ; remap table
        CLR     runw                    ; no run yet
        CLR     runw+1
        CLR     colour
ac_col  LDY     colptr
        LDA     cel_h
        STA     rows
; The usual run: starts here (nothing left of the last one), is 1-15 long and
; fits what is left of the column. A transparent one skips (LEAY); an opaque one
; jumps into a row of stores (the BRA's offset is patched: 30 - 2 * length).
ac_seg  LDD     runw
        BNE     ac_have                 ; a run's rest: the general way
        LDA     ,X+                     ; colour in the high nibble, length low
        TFR     A,B
        ANDB    #$0F
        BEQ     ac_back                 ; a long run
        CMPB    rows
        BHI     ac_back                 ; more than the column has left
        STB     seg_n
        LSRA
        LSRA
        LSRA
        LSRA
        BEQ     ac_fskip
        LDA     A,U                     ; remapped, marked opaque
        ORA     #$10
        ASLB
        NEGB
        ADDB    #30
        STB     ac_fj+1
ac_fj   BRA     ac_fe
        STA     14,Y
        STA     13,Y
        STA     12,Y
        STA     11,Y
        STA     10,Y
        STA     9,Y
        STA     8,Y
        STA     7,Y
        STA     6,Y
        STA     5,Y
        STA     4,Y
        STA     3,Y
        STA     2,Y
        STA     1,Y
        STA     ,Y
ac_fe   LDB     seg_n
ac_fskip LEAY   B,Y
        BRA     ac_rows
ac_back LEAX    -1,X                    ; the general way, from the run's start
        LDA     ,X+                     ; colour in the high nibble, length low
        TFR     A,B
        LSRA
        LSRA
        LSRA
        LSRA
        STA     colour
        CLRA
        ANDB    #$0F
        BNE     ac_len
        LDB     ,X+                     ; long run (0 = 256)
        BNE     ac_len
        INCA
ac_len  STD     runw
ac_have ; n = min(run, rows left in this column)
        TSTA
        BNE     ac_all                  ; run >= 256: the rest of the column
        CMPB    rows
        BLO     ac_n
ac_all  LDB     rows
ac_n    STB     seg_n
        LDA     colour
        BEQ     ac_skip
        LDA     A,U                     ; remapped, marked opaque
        ORA     #$10
ac_fill STA     ,Y+
        DECB
        BNE     ac_fill
        BRA     ac_adv
ac_skip LEAY    B,Y                     ; transparent: skip (B <= 128? see below)
        TSTB
        BPL     ac_adv
        LEAY    256,Y                   ; B was 128-255: LEAY B,Y took it as negative
ac_adv  LDB     seg_n
        CLRA
        PSHS    D
        LDD     runw
        SUBD    ,S++
        STD     runw
ac_rows LDA     rows
        SUBA    seg_n
        STA     rows
        LBNE    ac_seg
ac_cend LDD     colptr
        ADDD    colstep
        STD     colptr
        DEC     cols
        LBNE    ac_col
ac_out  LBSR    map_restore_all
        PULS    CC
        PULS    Y,U,PC

        IFNDEF  SCUMM_V3_FH_LIVE        ; (v3 masks with v3_actor_mask)
; ---- actor_mask(canvas_off, w, h, sx, sy) ------------------------------------
; Stack: 0 CC, 1-4 Y,U, 5-6 return, 7-8 canvas_off, 10 w, 12 h, 13-14 sx,
; 15-16 sy.
_actor_mask
        PSHS    Y,U
        PSHS    CC
        LBSR    map_save_all
        LBSR    map_canvas
        LDA     #BLK_VIEW_MASK
        STA     MMU_SLOT4
        LDD     7,S
        ADDD    #CANVAS
        STD     colptr
        LDA     10,S
        LBEQ    am_out
        STA     cols
        ; the rows on screen, once for all columns: canvas rows from
        ; m_skip, mask rows from m_r0, m_n of them
        CLR     m_skip
        LDD     15,S                    ; sy
        BPL     am_pos
        NEGA                            ; -sy
        NEGB
        SBCA    #0
        TSTA
        LBNE    am_out
        CMPB    12,S
        LBHS    am_out
        STB     m_skip
        CLRB
am_pos  TSTA
        LBNE    am_out                  ; below the play area
        CMPB    #ROWS
        LBHS    am_out
        STB     m_r0
        LDA     12,S                    ; n = h - skip, at most 128 - r0
        SUBA    m_skip
        STA     m_n
        LDA     #ROWS
        SUBA    m_r0
        CMPA    m_n
        BHS     am_nok
        STA     m_n
am_nok  LDD     13,S
        STD     px
am_col  LDD     px                      ; on screen?
        LBMI    am_next
        CMPD    #320
        LBGE    am_next
        ANDB    #$07
        LDX     #bit_tab
        LDA     B,X
        IFDEF   C64_ACTORS
        TST     _c64_half               ; (px is even: that pixel's and the next)
        BEQ     am_one
        LSRA
        ORA     B,X
am_one
        ENDC
        STA     bit
        LDD     px
        LSRA                            ; >> 3
        RORB
        LSRA
        RORB
        LSRA
        RORB                            ; B = column (0-39)
        LDX     #_mask_any              ; nothing in front in this column?
        LDA     B,X
        ANDA    bit
        BEQ     am_next
        LDA     #ROWS
        MUL
        ADDB    m_r0
        ADCA    #0
        ADDD    #$8000+VM_OFF
        TFR     D,X                     ; mask column, first row
        LDB     m_skip
        CLRA
        ADDD    colptr
        TFR     D,Y                     ; canvas column, first row
        LDB     m_n
        LDA     bit
        STA     am_and+1                ; patch the bit into the loop
am_px   LDA     ,X+
am_and  ANDA    #$00
        BEQ     am_k
        CLR     ,Y                      ; the room is in front: hide it
am_k    LEAY    1,Y
        DECB
        BNE     am_px
am_next LDD     px
        ADDD    #1
        IFDEF   C64_ACTORS
        TST     _c64_half
        BEQ     am_n1
        ADDD    #1
am_n1
        ENDC
        STD     px
        LDB     12,S                    ; next canvas column
        CLRA
        ADDD    colptr
        STD     colptr
        DEC     cols
        LBNE    am_col
am_out  LBSR    map_restore_all
        PULS    CC
        PULS    Y,U,PC

; mask_scan: A = first view column, B = count. _mask_any[c] = the OR of
; view mask column c (only columns 0-39): actor_mask skips any column whose
; pixels the room never covers. Maps the view mask into slot 4.
mask_scan
        STA     ms_col
        STB     ms_n
        BEQ     ms_out
        LDA     #BLK_VIEW_MASK
        STA     MMU_SLOT4
ms_c    LDA     ms_col
        CMPA    #VIEW_COLS
        BHS     ms_next
        LDB     #ROWS
        MUL
        ADDD    #$8000+VM_OFF
        TFR     D,X
        CLRA
        LDB     #ROWS
ms_r    ORA     ,X+
        DECB
        BNE     ms_r
        LDX     #_mask_any
        LDB     ms_col
        STA     B,X
ms_next INC     ms_col
        DEC     ms_n
        BNE     ms_c
ms_out  RTS
        ENDC

bit_tab FCB     $80,$40,$20,$10,$08,$04,$02,$01

; ---- actor_put(canvas_off, w, h, sx, sy, screen_block) -----------------------
; Stack: 0 CC, 1-4 Y,U, 5-6 return, 7-8 canvas_off, 10 w, 12 h, 13-14 sx,
; 15-16 sy, 18 screen_block.
_actor_put
        IFDEF   SCUMM_V3_FH_PROTOTYPE
        LDA     #ROWS
        STA     put_rows
        LDA     #SCREEN_ROW0
        STA     put_top
        BRA     ap_enter
; Same arguments as actor_put, followed by byte screen_top and viewport_rows.
_actor_put_fullheight
        LDA     15,S
        ADDA    17,S
        BCS     ap_invalid
        CMPA    #200
        BHI     ap_invalid
        LDA     15,S
        STA     put_top
        LDA     17,S
        STA     put_rows
        BRA     ap_enter
ap_invalid
        RTS
ap_enter
        ENDC
        PSHS    Y,U
        PSHS    CC
        LBSR    map_save_all
        LBSR    map_canvas
        ; rows: skip those above row 0, stop at row 127
        CLR     skip
        LDD     15,S                    ; sy
        STD     py
        LDB     12,S
        STB     rows
        LDD     py
        BPL     ap_top
        NEGA                            ; skip = -sy (< h, or nothing shows)
        NEGB
        SBCA    #0
        TSTA
        LBNE    ap_out
        CMPB    rows
        LBHS    ap_out
        STB     skip
        LDA     rows
        SUBA    skip
        STA     rows
        LDD     #0
        STD     py
ap_top  LDD     py                      ; rows past 127
        IFDEF   SCUMM_V3_FH_PROTOTYPE
        TSTA
        LBNE    ap_out
        CMPB    put_rows
        LBHS    ap_out
        ELSE
        CMPD    #ROWS
        LBGE    ap_out
        ENDC
        LDB     py+1
        ADDB    rows
        BCS     ap_clip
        IFDEF   SCUMM_V3_FH_PROTOTYPE
        CMPB    put_rows
        ELSE
        CMPB    #ROWS
        ENDC
        BLS     ap_rows_ok
        IFDEF   SCUMM_V3_FH_PROTOTYPE
ap_clip LDA     put_rows
        ELSE
ap_clip LDA     #ROWS
        ENDC
        SUBA    py+1
        STA     rows
ap_rows_ok
        LDB     py+1                    ; first screen row
        IFDEF   SCUMM_V3_FH_PROTOTYPE
        ADDB    put_top
        ELSE
        ADDB    #SCREEN_ROW0
        ENDC
        STB     rowbase
        LDD     7,S
        ADDD    #CANVAS
        ADDB    skip
        ADCA    #0
        STD     colptr
        LDA     10,S
        LBEQ    ap_out
        STA     cols
        LDD     13,S
        STD     px
ap_col  LDD     px
        LBMI    ap_next
        CMPD    #320
        LBGE    ap_next
        LSRA                            ; byte = px >> 1
        RORB
        STB     scr_col
        LDA     18,S
        LDB     rowbase
        LBSR    scr_open
        LDY     colptr
        LDA     rows
        STA     n
        IFDEF   C64_ACTORS
        TST     _c64_half
        LBNE    ap_wide
        ENDC
        LDA     px+1
        LSRA
        LBCS    ap_low
        ; even column with its right neighbour also on screen: both at once
        LDA     cols
        CMPA    #2
        LBLO    ap_high
        LDD     px
        CMPD    #318
        LBHI    ap_high
        PSHS    U
        LDB     14,S                    ; canvas column stride = h (U pushed)
        CLRA
        ADDD    colptr
        TFR     D,U                     ; U: right column, Y: left column
ap_part TFR     X,D                     ; rows up to the window's end at a
        NEGA                            ;  time, so the loop doesn't test
        ADDA    #$E0                    ;  the address on every row
        CMPA    n
        BLS     ap_cnt
        LDA     n
ap_cnt  STA     skip                    ; (free once the columns start)
        NEGA
        ADDA    n
        STA     n
ap_pair LDB     ,U+
        BITB    #$10
        BEQ     ap_r0
        LDA     ,Y+                     ; right opaque
        BITA    #$10
        BEQ     ap_ronly
        ANDB    #$0F                    ; both opaque: write the byte
        LSLA
        LSLA
        LSLA
        LSLA
        STB     tmp
        ORA     tmp
        STA     ,X
        BRA     ap_pn
ap_ronly
        ANDB    #$0F
        STB     tmp
        LDA     ,X
        ANDA    #$F0
        ORA     tmp
        STA     ,X
        BRA     ap_pn
ap_r0   LDA     ,Y+                     ; right transparent
        BITA    #$10
        BEQ     ap_pn                   ; both transparent: nothing
        LSLA
        LSLA
        LSLA
        LSLA
        STA     tmp
        LDA     ,X
        ANDA    #$0F
        ORA     tmp
        STA     ,X
ap_pn   LEAX    256,X
        DEC     skip
        BNE     ap_pair
        CMPX    #$E000
        BLO     ap_pnk
        LBSR    scr_slide
ap_pnk  TST     n
        BNE     ap_part
        PULS    U
        LDD     px                      ; two columns done
        ADDD    #2
        STD     px
        LDB     12,S
        CLRA
        LSLB
        ROLA
        ADDD    colptr
        STD     colptr
        DEC     cols
        DEC     cols
        LBNE    ap_col
        LBRA    ap_out
ap_high LDB     ,Y+                     ; left pixel: high nibble
        BITB    #$10
        BEQ     ap_hs
        LSLB
        LSLB
        LSLB
        LSLB
        LDA     ,X
        ANDA    #$0F
        STA     tmp
        ORB     tmp
        STB     ,X
ap_hs   LEAX    256,X
        CMPX    #$E000
        BLO     ap_hsk
        LBSR    scr_slide
ap_hsk
        DEC     n
        BNE     ap_high
        BRA     ap_next
ap_low  LDB     ,Y+                     ; right pixel: low nibble
        BITB    #$10
        BEQ     ap_ls
        ANDB    #$0F
        LDA     ,X
        ANDA    #$F0
        STA     tmp
        ORB     tmp
        STB     ,X
ap_ls   LEAX    256,X
        CMPX    #$E000
        BLO     ap_lsk
        LBSR    scr_slide
ap_lsk
        DEC     n
        BNE     ap_low
ap_next LDD     px
        ADDD    #1
        IFDEF   C64_ACTORS
        TST     _c64_half
        BEQ     ap_n1
        ADDD    #1
ap_n1
        ENDC
        STD     px
        LDB     12,S                    ; next canvas column
        CLRA
        ADDD    colptr
        STD     colptr
        DEC     cols
        LBNE    ap_col
ap_out  LBSR    map_restore_all
        PULS    CC
        PULS    Y,U,PC
        IFDEF   C64_ACTORS
; A C64 character's column: each canvas pixel is both halves of a screen byte
; (opaque ones are $10-$1F, so they index dbl_tab from 16 below). Rows go up
; to the screen window's end at a time, four to a pass.
ap_wide PSHS    U
        LDU     #dbl_tab-16
ap_wpart
        TFR     X,D                     ; rows left in the window: $e0 - XH
        NEGA
        ADDA    #$E0
        CMPA    n
        BLS     ap_wcnt
        LDA     n
ap_wcnt STA     skip                    ; (free once the columns start)
        NEGA
        ADDA    n
        STA     n
        LDA     skip
        ANDA    #3
        STA     tmp                     ; rows over
        LSR     skip
        LSR     skip                    ; passes of four
        BEQ     ap_wrest
ap_wquad
        LDB     ,Y+
        BEQ     ap_w0
        LDA     B,U
        STA     ,X
ap_w0
        LDB     ,Y+
        BEQ     ap_w1
        LDA     B,U
        STA     256,X
ap_w1
        LDB     ,Y+
        BEQ     ap_w2
        LDA     B,U
        STA     512,X
ap_w2
        LDB     ,Y+
        BEQ     ap_w3
        LDA     B,U
        STA     768,X
ap_w3
        LEAX    1024,X
        DEC     skip
        BNE     ap_wquad
ap_wrest
        TST     tmp
        BEQ     ap_wend
ap_wone LDB     ,Y+
        BEQ     ap_wclear
        LDA     B,U
        STA     ,X
ap_wclear
        LEAX    256,X
        DEC     tmp
        BNE     ap_wone
ap_wend CMPX    #$E000
        BLO     ap_wok
        LBSR    scr_slide
ap_wok  TST     n
        BNE     ap_wpart
        PULS    U
        LBRA    ap_next
dbl_tab FCB     $00,$11,$22,$33,$44,$55,$66,$77,$88,$99,$AA,$BB,$CC,$DD,$EE,$FF
        ENDC

; ---- comp_restore(strip0, strips, row0, rows, screen_block) -------------------
; Stack: 0 CC, 1-4 Y,U, 5-6 return, 8 strip0, 10 strips, 12 row0, 14 rows,
; 16 screen_block.
_comp_restore
        PSHS    Y,U
        PSHS    CC
        LBSR    map_save_all
        LDA     10,S
        LBEQ    cr_out
        STA     cols
        LDA     14,S
        LBEQ    cr_out
        LDA     8,S
        STA     strip
cr_strip
        LDA     strip
        CMPA    #VIEW_COLS
        LBHS    cr_out
        ADDA    _comp_rot               ; the composite is a ring
        CMPA    #COMP_RING
        BLO     cr_nr
        SUBA    #COMP_RING
cr_nr   STA     cr_slot
        LSRA                            ; composite block, offset
        LSRA
        LSRA
        LSRA
        ADDA    #BLK_COMP
        STA     MMU_SLOT1
        LDA     cr_slot
        ANDA    #$0F
        LSLA
        CLRB
        PSHS    D
        LDB     14,S                    ; row0 (moved by the push)
        CLRA
        LSLB
        ROLA
        LSLB
        ROLA
        ADDD    ,S++
        ADDD    #$2000
        TFR     D,U
        LDB     strip                   ; screen: row 16 + row0, byte strip * 4
        LSLB
        LSLB
        STB     scr_col
        LDA     16,S
        LDB     12,S
        ADDB    #SCREEN_ROW0
        LBSR    scr_open
        LDA     14,S                    ; rows
        STA     n
        IFDEF   SCUMM_V3_FH_LIVE
cr_row  PULU    D,Y                     ; the 4 bytes in one go (as comp_rows.asm)
        STD     ,X
        STY     2,X
        LEAX    256,X
        CMPX    #$E000
        BLO     cr_k
        LBSR    scr_slide
cr_k    DEC     n
        BNE     cr_row
        ELSE
        ; rows up to the window's end at a time, four to a loop
cr_part TFR     X,D                     ; A = X's high byte
        NEGA
        ADDA    #$E0                    ; rows left before $E000
        CMPA    n
        BLS     cr_cnt
        LDA     n
cr_cnt  STA     skip                    ; this part
        NEGA
        ADDA    n
        STA     n                       ; after it
        LDA     skip
        ANDA    #3
        BEQ     cr_quad
        STA     tmp
cr_one  PULU    D,Y
        STD     ,X
        STY     2,X
        LEAX    256,X
        DEC     tmp
        BNE     cr_one
cr_quad LDA     skip
        LSRA
        LSRA
        BEQ     cr_end
        STA     tmp
cr_four PULU    D,Y
        STD     ,X
        STY     2,X
        LEAX    256,X
        PULU    D,Y
        STD     ,X
        STY     2,X
        LEAX    256,X
        PULU    D,Y
        STD     ,X
        STY     2,X
        LEAX    256,X
        PULU    D,Y
        STD     ,X
        STY     2,X
        LEAX    256,X
        DEC     tmp
        BNE     cr_four
cr_end  CMPX    #$E000
        BLO     cr_k
        LBSR    scr_slide
cr_k    TST     n
        BNE     cr_part
        ENDC
        INC     strip
        DEC     cols
        LBNE    cr_strip
cr_out  LBSR    map_restore_all
        PULS    CC
        PULS    Y,U,PC

; ---- screen_clear(row0, rows, screen_block) -----------------------------------
; Clear play-area rows row0.. (all 320 pixels) to colour 0 (the flashlight's
; darkness). Stack: 0 CC, 1-4 Y,U, 5-6 return, 8 row0, 10 rows,
; 12 screen_block.
_screen_clear
        PSHS    Y,U
        PSHS    CC
        LBSR    map_save_all
        LDA     10,S
        BEQ     sc_out
        STA     n
        CLR     scr_col
        LDA     12,S
        LDB     8,S
        ADDB    #SCREEN_ROW0
        LBSR    scr_open
sc_row  LDD     #0
        LDY     #20
sc_loop STD     ,X++
        STD     ,X++
        STD     ,X++
        STD     ,X++
        LEAY    -1,Y
        BNE     sc_loop
        LEAX    256-160,X
        CMPX    #$E000
        BLO     sc_k
        LBSR    scr_slide
sc_k    DEC     n
        BNE     sc_row
sc_out  LBSR    map_restore_all
        PULS    CC
        PULS    Y,U,PC

; ---- view_mask_copy(left) ---------------------------------------------------
; Stack: 0 CC, 1-4 Y,U, 5-6 return, 8 left.
        IFNDEF  SCUMM_V3_FH_LIVE        ; (v3 keeps its mask by strips)
_view_mask_copy
        PSHS    Y,U
        PSHS    CC
        LBSR    map_save_all
        LDA     #BLK_ROOM_MASK
        STA     MMU_SLOT4
        INCA
        STA     MMU_SLOT5
        LDA     #BLK_VIEW_MASK
        STA     MMU_SLOT6
        LDA     8,S                     ; (left + first) * 128
        ADDA    10,S
        CLRB
        LSRA
        RORB
        ADDD    #$8000
        TFR     D,X
        LDA     10,S                    ; first * 128
        LDB     #ROWS
        MUL
        ADDD    #$C000+VM_OFF
        TFR     D,U
        LDA     12,S                    ; count
        TST     _cpu_is_6309            ; 6309 code on a 6309
        LBEQ    cpu9_8
        LDB     #ROWS                   ; a block move
        MUL
        TFR     D,W
        TFM     X+,U+
        LBRA    cpuend_8
cpu9_8
        LDB     #ROWS/2
        MUL
        TFR     D,Y
vm_loop LDD     ,X++
        STD     ,U++
        LEAY    -1,Y
        BNE     vm_loop
cpuend_8
        LDA     10,S                    ; those columns' flags
        LDB     12,S
        LBSR    mask_scan
        LBSR    map_restore_all
        PULS    CC
        PULS    Y,U,PC
        ENDC

        IFNDEF  SCUMM_V3_FH_LIVE
; ---- view_mask_object(src_block, src_off, col0, row0, cols, rows) -----------
; Stack: 0 CC, 1-4 Y,U, 5-6 return, 8 src_block, 9-10 src_off, 12 col0,
; 14 row0, 16 cols, 18 rows. Source in slots 4-5 (sliding on at $A000),
; view mask in slot 6.
_view_mask_object
        PSHS    Y,U
        PSHS    CC
        LBSR    map_save_all
        LDA     #BLK_VIEW_MASK
        STA     MMU_SLOT6
        LDD     9,S                     ; source block and pointer
        LSRA
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    8,S
        STA     src_blk
        STA     MMU_SLOT4
        INCA
        STA     MMU_SLOT5
        LDD     9,S
        ANDA    #$1F
        ADDD    #$8000
        TFR     D,X
        LDA     16,S
        LBEQ    vo_done
        STA     cols
        LDA     12,S
        STA     strip
        CLR     run                     ; RLE: bytes left in this run
vo_col  LDA     strip                   ; this column stored?
        CMPA    #VIEW_COLS
        BLO     vo_on
        LDU     #0
        BRA     vo_rows
vo_on   CLRB
        LSRA                            ; strip * 128
        RORB
        ADDD    #$C000+VM_OFF
        TFR     D,U
vo_rows LDA     14,S
        STA     py                      ; row
        LDA     18,S
        STA     rows
vo_px   LDA     run
        BNE     vo_more
        LBSR    vo_getb                 ; new run
        TFR     A,B
        ANDB    #$7F
        STB     run
        ANDA    #$80
        STA     fill
        BEQ     vo_more0
        LBSR    vo_getb
        STA     colour
vo_more0
        TST     run
        BNE     vo_more
        BRA     vo_px                   ; empty run
vo_more DEC     run
        LDA     fill
        BNE     vo_fill
        LBSR    vo_getb
        BRA     vo_put
vo_fill LDA     colour
vo_put  CMPU    #0
        BEQ     vo_np
        LDB     py
        CMPB    #ROWS
        BHS     vo_np
        STA     B,U                     ; B < 128: positive offset
vo_np   INC     py
        DEC     rows
        BNE     vo_px
        INC     strip
        DEC     cols
        BNE     vo_col
vo_done LDA     src_blk                 ; offset after the mask
        SUBA    8,S
        LSLA
        LSLA
        LSLA
        LSLA
        LSLA
        CLRB
        PSHS    D
        TFR     X,D
        SUBD    #$8000
        ADDD    ,S++
        PSHS    D
        LDA     14,S                    ; col0 (D pushed): its columns' flags
        LDB     18,S                    ; cols
        LBSR    mask_scan
        LBSR    map_restore_all
        PULS    D
        PULS    CC
        PULS    Y,U,PC
vo_getb LDA     ,X+
        CMPX    #$A000
        BLO     vg_ok
        PSHS    A
        LEAX    -$2000,X
        LDA     src_blk
        INCA
        STA     src_blk
        STA     MMU_SLOT4
        INCA
        STA     MMU_SLOT5
        PULS    A
vg_ok   RTS
        ENDC

zero_byte       FCB     0
        ENDSECTION

        SECTION bss
        IFDEF   C64_ACTORS
_c64_half RMB   1
        ENDC
        IFDEF   SCUMM_V3_FH_PROTOTYPE
put_rows        RMB     1
put_top         RMB     1
        ENDC
cols            RMB     1
rows            RMB     1
cel_h           RMB     1
can_h           RMB     1
colptr          RMB     2
colstep         RMB     2
run             RMB     1
colour          RMB     1
m_skip          RMB     1
m_r0            RMB     1
m_n             RMB     1
ms_col          RMB     1
ms_n            RMB     1
_mask_any       RMB     VIEW_COLS       ; OR of each view mask column
runw            RMB     2
seg_n           RMB     1
fill            RMB     1
bit             RMB     1
px              RMB     2
py              RMB     2
skip            RMB     1
rowbase         RMB     2
n               RMB     1
tmp             RMB     1
strip           RMB     1
src_blk         RMB     1
scr_cur         RMB     1               ; screen block in slot 4
scr_col         RMB     1               ; scr_open's column
scr_lo          RMB     1
_scr_xoff_a     RMB     1               ; each screen's horizontal offset
_scr_xoff_b     RMB     1
_comp_rot       RMB     1               ; composite strip of view strip 0
cr_slot         RMB     1
        ENDSECTION

