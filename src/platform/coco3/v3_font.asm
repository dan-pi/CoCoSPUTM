; SPUTM-CoCo - the game's own fonts (tools/coco3/mkcharset.py): letters of
; their own widths at any pixel, over whatever is there, with a black outline
; one pixel wide in the fonts that have one.
;
;   void    fnt_select(uint8_t charset);     fnt_height is then its height
;   uint8_t fnt_width(uint8_t c);            how far on the next letter goes
;   uint8_t fnt_draw(uint8_t screen_block, uint16_t x, uint8_t y, uint8_t c,
;                    uint8_t colour);        the same
;
; Four pixels (two bytes) at a time: the outline's bits pick the pixels that
; stay from a table, the letter's bits its colour from another. The outline of
; a row is the letter's bits in it and in the rows above and below, and those
; moved a pixel to each side.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

MMU4    EQU     $FFA4
MMU5    EQU     $FFA5
MMU6    EQU     $FFA6
; FNT_BLK, FNT_OFF: the fonts' block and place in it (the Makefile's; memmap.h)
FNT_AT  EQU     $C000+FNT_OFF
; (Monkey Island's charset 3, its upside-down one, doesn't fit there: it is at
; the end of FNT3_BLK, this bank's own block)

        SECTION code
_fnt_select     EXPORT
_fnt_width      EXPORT
_fnt_draw       EXPORT
_fnt_height     EXPORT
_fnt_outlined   EXPORT
_fnt_shadow     EXPORT
        IMPORT  scr_xoff_row            ; actor_asm.asm

fnt     FDB     0                       ; the charset, at $C000
        IFDEF   FNT3_BLK
set_in  FCB     FNT_BLK                 ;  in this block
        ENDC
_fnt_height FCB 0
_fnt_outlined FCB 0                     ; (after the height: fnt_select sets both)
_fnt_shadow FCB 0                       ; the outline goes right and down only (v3)
col_key FCB     $FF                     ; the colour ftab is for
; pixels that stay, for four bits of outline
stay    FDB     $FFFF,$FFF0,$FF0F,$FF00,$F0FF,$F0F0,$F00F,$F000
        FDB     $0FFF,$0FF0,$0F0F,$0F00,$00FF,$00F0,$000F,$0000
ftab    RMB     32                      ; the letter's pixels, for four bits

_fnt_select
        LDA     MMU6
        ANDA    #$3F
        PSHS    A
        LDA     #FNT_BLK
        STA     MMU6
        LDB     4,S
        CMPB    #4
        BHI     fs_out
        LDX     #FNT_AT
        ASLB
        ABX
        LDX     ,X
        BEQ     fs_out                  ; (no such charset: as it was)
        STX     fnt
        IFDEF   FNT3_BLK
        LDA     #FNT_BLK
        LDB     4,S
        CMPB    #3
        BNE     fs_blk
        LDA     #FNT3_BLK
fs_blk  STA     set_in
        STA     MMU6
        ENDC
        LDD     ,X
        STD     _fnt_height             ; and flags
fs_out  PULS    A
        STA     MMU6
        RTS

; B = a character -> X = its glyph, Z set if there is none
; (the accented letters the English games print are packed at codes they don't
; use: 130, e acute, at 30, 136, e circumflex, at 31. 250 is a space where the
; line isn't to be broken)
glyph   LDX     fnt
        BEQ     gl_no
        TSTB
        BPL     gl_1
        IFDEF   FNT_GERMAN
        PSHS    X
        LDX     #gl_codes
gl_m    LDA     ,X+
        BEQ     gl_mx
        CMPB    ,X+
        BNE     gl_m
        TFR     A,B
gl_mx   PULS    X
        ELSE
        CMPB    #250
        BNE     gl_2
        LDB     #32+128
gl_2    CMPB    #136
        BNE     gl_3
        LDB     #31+128
gl_3    CMPB    #130
        BNE     gl_1
        LDB     #30
        ENDC
gl_1
        ANDB    #$7F
        SUBB    2,X
        BLO     gl_none
        CMPB    3,X
        BHS     gl_none
        LEAX    4,X
        ABX
        ABX
        LDX     ,X
gl_no   RTS
gl_none LDX     #0
        RTS
        IFDEF   FNT_GERMAN
; where a letter is, its code (the places are those of characters that no text
; of the sampler's has: Makefile.coco3, E_ACCENTS)
gl_codes FCB    30,130,31,136,32,250
        FCB     91,142,92,153,42,154    ; A, O, U umlaut
        FCB     123,132,124,148,35,129  ; a, o, u umlaut
        FCB     36,225                  ; sharp s
        FCB     0
        ENDC

_fnt_width
        LDA     MMU6
        ANDA    #$3F
        PSHS    A
        IFDEF   FNT3_BLK
        LDA     set_in
        ELSE
        LDA     #FNT_BLK
        ENDC
        STA     MMU6
        LDB     4,S
        BSR     glyph
        BEQ     fw_no
        LDB     ,X
        BRA     fw_out
fw_no   CLRB
fw_out  PULS    A
        STA     MMU6
        CLRA
        RTS

; the frame, from U
W0      EQU     0                       ; the letter's row, 24 bits
W1      EQU     1
W2      EQU     2
M0      EQU     3                       ; its outline's
M1      EQU     4
M2      EQU     5
PREV    EQU     6                       ; the letter's rows as kept: above,
CUR     EQU     8                       ;  this,
NEXT    EQU     10                      ;  below
LEFT    EQU     12                      ; rows still to draw
KEPT    EQU     13                      ; rows still to read
SHIFT   EQU     14                      ; pixels right: 0 or 1
NIBS    EQU     15                      ; fours of pixels in a row
COL     EQU     16                      ; the first's byte in the 256 of a row
AT      EQU     17                      ;  and the one at hand
ROW     EQU     18                      ; the row's bytes
ADV     EQU     20
KIND    EQU     21
BARE    EQU     22                      ; no outline
N       EQU     23
YY      EQU     24                      ; the screen row
FRAME   EQU     25
S4      EQU     FRAME                   ; the blocks that were there
S5      EQU     FRAME+1
S6      EQU     FRAME+2
ARGS    EQU     FRAME+3+4+2             ; (blocks; Y, U; return)
A_SCR   EQU     ARGS+1
A_X     EQU     ARGS+2
A_Y     EQU     ARGS+5
A_C     EQU     ARGS+7
A_COL   EQU     ARGS+9

_fnt_draw
        PSHS    Y,U
        LDB     MMU6
        ANDB    #$3F
        PSHS    B
        LDD     MMU4
        ANDA    #$3F
        ANDB    #$3F
        PSHS    D
        LEAS    -FRAME,S
        LEAU    ,S
        CLR     ADV,U
        IFDEF   FNT3_BLK
        LDA     set_in
        ELSE
        LDA     #FNT_BLK
        ENDC
        STA     MMU6
        LDB     A_C,U
        LBSR    glyph
        LBEQ    fd_out
        LDA     ,X+
        STA     ADV,U
        LDD     ,X++                    ; kind, rows
        STA     KIND,U
        TFR     B,A
        ANDB    #$0F
        LBEQ    fd_out                  ; (a space)
        STB     KEPT,U
        STB     LEFT,U
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    A_Y,U
        STA     YY,U
        TFR     X,Y                     ; the glyph's rows
        LDB     _fnt_outlined           ; (any value but 0 is yes)
        BEQ     fd_k0
        LDB     #1
fd_k0   EORB    #1
        LDA     KIND,U
        BITA    #$40
        BEQ     fd_k1
        LDB     #1
fd_k1   STB     BARE,U
        LDB     KIND,U                  ; where its first column goes (kept + 4)
        ANDB    #$1F
        CLRA
        ADDD    A_X,U
        SUBD    #4
        TST     BARE,U
        BNE     fd_x1
        INC     LEFT,U                  ; (a row above and one below)
        INC     LEFT,U
        DEC     YY,U
        SUBD    #1
fd_x1   LBMI    fd_out                  ; (off the left)
        CMPD    #310
        LBHI    fd_out                  ; (the right: the lines are broken before)
        CLR     SHIFT,U
        LSRA
        RORB
        BCC     fd_even
        INC     SHIFT,U
fd_even STB     COL,U
        LDA     A_SCR,U
        LDB     YY,U
        CMPB    #255                    ; (an outline above the screen's top:
        BNE     fd_y1                   ;  that row is passed over)
        CLRB
fd_y1   CMPB    #200
        LBHS    fd_out
        LBSR    scr_xoff_row
        ADDB    COL,U
        STB     COL,U
        LDB     #3                      ; 8 columns, 2 of outline, 1 of shift
        TST     KIND,U
        BPL     fd_n
        LDB     #5                      ; 16
fd_n    STB     NIBS,U
        LDA     YY,U                    ; the screen's blocks
        CMPA    #255
        BNE     fd_y2
        CLRA
fd_y2
        LSRA
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    A_SCR,U
        STA     MMU4
        INCA
        STA     MMU5
        LDA     YY,U
        CMPA    #255
        BNE     fd_y3
        LDA     #$7F                    ; (then $80)
        BRA     fd_y4
fd_y3   ANDA    #$1F
        ORA     #$80
fd_y4   CLRB
        STD     ROW,U
        LDA     A_COL,U                 ; the colour's table
        ANDA    #$0F
        CMPA    col_key
        BEQ     fd_tab
        STA     col_key
        LBSR    colours
fd_tab  LDD     #0
        STD     PREV,U
        STD     CUR,U
        LBSR    fetch                   ; the first row
        TST     BARE,U
        LBNE    bare
; ---- outlined ---------------------------------------------------------------
line    LDD     CUR,U                   ; the letter, in the 24 bits
        STD     W0,U
        CLR     W2,U
        LSR     W0,U                    ; past the outline's column
        ROR     W1,U
        ROR     W2,U
        ORA     PREV,U
        ORB     PREV+1,U
        CLR     M0,U                    ; a shadow: none to the left
        CLR     M1,U
        CLR     M2,U
        TST     _fnt_shadow
        BNE     ln_m
        ORA     NEXT,U                  ;  or above
        ORB     NEXT+1,U
        STD     M0,U                    ; it, one and two to the right, together
ln_m
        LSRA
        RORB
        ROR     M2,U
        PSHS    D
        ORA     M0,U
        ORB     M1,U
        STD     M0,U
        LDA     M2,U
        STA     N,U
        PULS    D
        LSRA
        RORB
        ROR     N,U
        ORA     M0,U
        ORB     M1,U
        STD     M0,U
        LDA     N,U
        ORA     M2,U
        STA     M2,U
        LDA     SHIFT,U
        BEQ     ln_go
        LSR     W0,U
        ROR     W1,U
        ROR     W2,U
        LSR     M0,U
        ROR     M1,U
        ROR     M2,U
ln_go   LDB     YY,U
        CMPB    #200
        BHS     ln_next
        LBSR    put
ln_next INC     YY,U
        INC     ROW,U
        DEC     LEFT,U
        LBEQ    fd_out
        LDD     CUR,U
        STD     PREV,U
        LDD     NEXT,U
        STD     CUR,U
        LBSR    fetch
        LBRA    line
; ---- plain ------------------------------------------------------------------
bare    LDD     NEXT,U
        STD     W0,U
        CLR     W2,U
        LDA     SHIFT,U
        BEQ     ba_go
        LSR     W0,U
        ROR     W1,U
        ROR     W2,U
ba_go   LDD     W0,U
        STD     M0,U
        LDA     W2,U
        STA     M2,U
        LDB     YY,U
        CMPB    #200
        BHS     fd_out
        BSR     put
        INC     YY,U
        INC     ROW,U
        BSR     fetch
        DEC     LEFT,U
        BNE     bare
fd_out  LDB     ADV,U
        LEAS    FRAME,S
        PULS    X                       ; (D is the answer)
        PSHS    B
        TFR     X,D
        STA     MMU4
        STB     MMU5
        LDB     1,S
        STB     MMU6
        PULS    B
        LEAS    1,S
        CLRA
        PULS    Y,U,PC

; the next row of the glyph into NEXT (0 past the last)
fetch   LDD     #0
        TST     KEPT,U
        BEQ     fe_go
        DEC     KEPT,U
        LDA     ,Y+
        TST     KIND,U
        BPL     fe_go
        LDB     ,Y+
fe_go   STD     NEXT,U
        RTS

; the row W, M on the screen, four pixels at a time from the left
put     LDA     COL,U
        STA     AT,U
        LDA     NIBS,U
        STA     N,U
        LDB     M0,U
        LDA     W0,U
        BSR     high
        BEQ     pu_out
        LDB     M0,U
        LDA     W0,U
        BSR     low
        BEQ     pu_out
        LDB     M1,U
        LDA     W1,U
        BSR     high
        BEQ     pu_out
        LDB     M1,U
        LDA     W1,U
        BSR     low
        BEQ     pu_out
        LDB     M2,U
        LDA     W2,U
        BSR     high
pu_out  RTS

high    LSRB
        LSRB
        LSRB
        ANDB    #$1E
        BEQ     nib_no
        LSRA
        LSRA
        LSRA
        BRA     nib
low     ASLB
        ANDB    #$1E
        BEQ     nib_no
        ASLA
nib     ANDA    #$1E                    ; A: the letter's four, B: the outline's
        PSHS    A,B
        LDX     ROW,U
        LDB     AT,U
        INCB
        BEQ     nib_end                 ; (at the row's last byte)
        DECB
        ABX
        LDB     1,S
        PSHS    X
        LDX     #stay
        ABX
        LDD     ,X
        PULS    X
        ANDA    ,X
        ANDB    1,X
        PSHS    D
        LDB     2,S
        PSHS    X
        LDX     #ftab
        ABX
        LDD     ,X
        PULS    X
        ORA     ,S+
        ORB     ,S+
        STD     ,X
nib_un  LEAS    2,S
nib_no  LDB     AT,U
        ADDB    #2
        STB     AT,U
        DEC     N,U                     ; (Z: the last)
        RTS
nib_end LDB     1,S                     ; its second byte is the row's first
        LDX     #stay
        ABX
        LDD     ,X
        LDX     ROW,U
        ANDB    ,X
        LEAX    255,X
        ANDA    ,X
        PSHS    D
        LDB     2,S
        LDX     #ftab
        ABX
        LDD     ,X
        ORA     ,S+
        ORB     ,S+
        LDX     ROW,U
        STB     ,X
        STA     255,X
        BRA     nib_un

; ftab for colour A
colours PSHS    A,Y
        ASLA
        ASLA
        ASLA
        ASLA
        ORA     ,S
        STA     ,S                      ; both pixels of a byte
        LDX     #stay                   ; (inverted: the pixels for four bits)
        LDY     #ftab
co_lp   LDD     ,X++
        COMA
        COMB
        ANDA    ,S
        ANDB    ,S
        STD     ,Y++
        CMPX    #stay+32
        BNE     co_lp
        PULS    A,Y,PC
        ENDSECTION
