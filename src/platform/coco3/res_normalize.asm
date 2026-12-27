; SPUTM-CoCo - load-time resource conversion (6809).
; The disks hold each resource's bytes as the original game has them, so
; they are converted here, after a resource has been read into the heap.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.
;
; v3 (the LFL reader has already undone the files' XOR):
; uint8_t v3_normalize(uint8_t block, uint16_t offset, uint16_t length,
;                      uint8_t kind)
;   Rooms go to v3_room_normalize; costumes are converted here; anything
;   else is left alone. Returns 0 (nothing written) for a bad header.
; v2:
; uint8_t v2_normalize(uint8_t block, uint16_t offset, uint16_t length,
;                      uint8_t kind)
;   kind 0 a room, 1 a costume, 2 a script. Every byte is XORed with $FF,
;   then the words the engine reads are swapped: the size, and for rooms
;   and costumes what big_endian_room and costume_words() of
;   tools/coco3/mkgamedisks.py list. Returns 0 for a bad costume header.
;
; A costume's words are first all marked in a bitmap (every read sees the
; original bytes), then each marked word is swapped once: tables and cels
; are shared, so swapping while walking would swap some twice. The level
; tables lie together before the first cel, so one walk from the lowest of
; them covers all; this marks the same words as costume_words() for every
; Loom, Indy3, Maniac Mansion and Zak costume.
;
; Slots 4-5 show the two blocks around the word in hand, slot 6 the bitmap
; (the disk scratch block, free once the resource has been copied).

        SECTION code

        IFDEF   SCUMM_V3
        IMPORT  _v3_room_normalize
_v3_normalize   EXPORT
        ELSE
_v2_normalize   EXPORT
        ENDC

MMU4    EQU     $FFA4
MMU5    EQU     $FFA5
MMU6    EQU     $FFA6
BITMAP  EQU     $C000
BITBLK  EQU     $3A             ; BLK_DISK_SCRATCH

SAVE4   EQU     0               ; frame, from U
SAVE5   EQU     1
SAVE6   EQU     2
FIRST   EQU     3               ; lowest cel offset found
AT      EQU     5
CEL     EQU     7
BYTES   EQU     9               ; bitmap bytes in use
COUNT   EQU     11
BITS    EQU     12
FRAME   EQU     13
BLOCK   EQU     FRAME+7         ; arguments
OFFSET  EQU     FRAME+8
LENGTH  EQU     FRAME+10
KIND    EQU     FRAME+13                ; (a char: the low byte)

        IFDEF   SCUMM_V3
_v3_normalize
        LDA     9,S                     ; kind
        LBEQ    _v3_room_normalize      ; 0: V3_LFL_ROOM
        CMPA    #1                      ; V3_LFL_COSTUME
        BEQ     nm_v3
        LDD     #1
        RTS
nm_v3   BSR     nm_enter
        LBSR    cn_costume
        BRA     nm_leave
        ELSE
_v2_normalize
        BSR     nm_enter
        LDA     KIND,U
        CMPA    #1
        BNE     nm_plain
        LBSR    nm_invert
        LBSR    cn_costume              ; reads the size before it is swapped
        TSTB
        BEQ     nm_leave
        LDD     #0
        LBSR    nm_swap
        LDB     #1
        BRA     nm_leave
nm_plain
        LBSR    nm_invert
        LDA     KIND,U
        BEQ     nm_room
        LDD     #0                      ; a script: its size word
        LBSR    nm_swap
        LDB     #1
        BRA     nm_leave
nm_room LDY     #nm_header              ; a room's header words
nm_hdr  CLRA
        LDB     ,Y+
        LBSR    nm_swap
        CMPY    #nm_header+12
        BLO     nm_hdr
        LDD     #20
        LBSR    cn_map
        LDA     ,X                      ; objects
        BEQ     nm_done
        STA     COUNT,U
        LDY     #28                     ; their image offsets
nm_obj  TFR     Y,D
        LBSR    nm_swap
        LEAY    2,Y
        DEC     COUNT,U
        BNE     nm_obj
nm_done LDB     #1
        BRA     nm_leave
        ENDC

; save the caller's U and Y and the slots, make the frame (U)
nm_enter
        PULS    X                       ; our return address
        PSHS    U,Y
        LEAS    -FRAME,S
        TFR     S,U
        LDA     MMU4
        STA     SAVE4,U
        LDA     MMU5
        STA     SAVE5,U
        LDA     MMU6
        STA     SAVE6,U
        JMP     ,X

; B = the result: restore and return to the caller
nm_leave
        LDA     SAVE4,U
        STA     MMU4
        LDA     SAVE5,U
        STA     MMU5
        LDA     SAVE6,U
        STA     MMU6
        CLRA
        LEAS    FRAME,S
        PULS    Y,U,PC

        IFNDEF  SCUMM_V3
nm_header
        FCB     0,2,4,6,8,10,12,14,16,18,24,26

; D = a resource offset: swap the word there
nm_swap LBSR    cn_map
        LDD     ,X
        EXG     A,B
        STD     ,X
        RTS

; XOR every byte with $FF, a block at a time
nm_invert
        LDD     #0
        STD     AT,U
nm_blk  LDD     AT,U
        LBSR    cn_map                  ; X = $8000-$9FFF
        LDD     #$A000                  ; bytes to the end of the block,
        PSHS    X
        SUBD    ,S++
        PSHS    D
        LDD     LENGTH,U                ; or of the resource
        SUBD    AT,U
        CMPD    ,S
        BHS     nm_blk2
        STD     ,S
nm_blk2 LDD     AT,U
        ADDD    ,S
        STD     AT,U
        STD     CEL,U
        PULS    D                       ; this run's length, at least 1
        PSHS    B                       ; n mod 8 follows the groups
        LSRA
        RORB
        LSRA
        RORB
        LSRA
        RORB
        TFR     D,Y
        LEAY    ,Y                      ; (TFR sets no flags)
        BEQ     nm_rest
nm_group                                ; 8 bytes a turn
        LDD     ,X
        COMA
        COMB
        STD     ,X++
        LDD     ,X
        COMA
        COMB
        STD     ,X++
        LDD     ,X
        COMA
        COMB
        STD     ,X++
        LDD     ,X
        COMA
        COMB
        STD     ,X++
        LEAY    -1,Y
        BNE     nm_group
nm_rest PULS    B
        ANDB    #7
        BEQ     nm_next
nm_byte COM     ,X+
        DECB
        BNE     nm_byte
nm_next LDD     CEL,U
        CMPD    LENGTH,U
        BLO     nm_blk
        RTS
        ENDC

; the costume header's fields: v4's starts with a 6-byte block header and
; has 16 colours where v3 has one
        IFDEF   SCUMM_V4
CH_ANIMS        EQU     6
CH_FORMAT       EQU     7
CH_CMDS         EQU     24
CH_LEVELS       EQU     26
        ELSE
CH_ANIMS        EQU     4
CH_FORMAT       EQU     5
CH_CMDS         EQU     7
CH_LEVELS       EQU     9
        ENDC
CH_OFFSETS      EQU     CH_LEVELS+32    ; the animations' offsets

; convert the costume; B = 0 if its header is wrong (then nothing is written)
cn_costume
        LDD     LENGTH,U
        CMPD    #CH_OFFSETS
        LBLO    cn_bad
        LDD     #0
        LBSR    cn_le
        CMPD    LENGTH,U
        LBNE    cn_bad
        LDD     #CH_FORMAT
        LBSR    cn_map
        LDA     ,X
        ANDA    #$7E                    ; $58 or $59, with or without bit 7
        CMPA    #$58
        LBNE    cn_bad
        LDD     #CH_ANIMS
        LBSR    cn_map
        LDA     ,X                      ; animations - 1
        INCA
        STA     COUNT,U                 ; (0 is 256)

        LDA     #BITBLK                 ; clear the bitmap
        STA     MMU6
        LDD     LENGTH,U
        LSRA
        RORB
        LSRA
        RORB
        LSRA
        RORB
        ADDD    #1
        STD     BYTES,U
        TFR     D,Y
        LDX     #BITMAP
cn_clear
        CLR     ,X+
        LEAY    -1,Y
        BNE     cn_clear

        LDD     #CH_CMDS                ; the animation commands' offset
        LBSR    cn_mark

        LDY     #CH_OFFSETS             ; animation offsets and their masks
cn_anim TFR     Y,D
        LBSR    cn_mark
        LBSR    cn_le
        CMPD    #0
        BEQ     cn_anim2
        CMPD    LENGTH,U
        BHS     cn_anim2
        LBSR    cn_mark
cn_anim2
        LEAY    2,Y
        DEC     COUNT,U
        BNE     cn_anim

        LDD     LENGTH,U
        STD     FIRST,U
        LDY     #CH_LEVELS              ; the 16 level table offsets
        LDD     #$FFFF
        STD     CEL,U                   ; the lowest of them
cn_tab  TFR     Y,D
        BSR     cn_mark
        BSR     cn_le
        CMPD    CEL,U
        BHS     cn_tab2
        STD     CEL,U
cn_tab2 LEAY    2,Y
        CMPY    #CH_OFFSETS
        BLO     cn_tab

        LDY     CEL,U                   ; every table, up to the first cel
cn_entry
        TFR     Y,D
        ADDD    #1
        CMPD    LENGTH,U
        LBHS    cn_swapall
        CMPY    FIRST,U
        LBHS    cn_swapall
        TFR     Y,D
        BSR     cn_mark
        BSR     cn_le
        CMPD    #0
        BEQ     cn_entry2
        STD     CEL,U
        LDD     LENGTH,U
        SUBD    #12
        CMPD    CEL,U
        BLO     cn_entry2
        LDA     #6                      ; a cel's six header words
        STA     COUNT,U
        LDD     CEL,U
        CMPD    FIRST,U
        BHS     cn_cel
        STD     FIRST,U
cn_cel  BSR     cn_mark
        ADDD    #2
        DEC     COUNT,U
        BNE     cn_cel
cn_entry2
        LEAY    2,Y
        BRA     cn_entry

; D = a costume offset: map it, X = its address
cn_map  ADDD    OFFSET,U
        TFR     D,X
        LSRA
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    BLOCK,U
        STA     MMU4
        INCA
        STA     MMU5
        TFR     X,D
        ANDA    #$1F
        ORA     #$80
        TFR     D,X
        RTS

; D = a costume offset: D = the word there, low byte first
cn_le   BSR     cn_map
        LDD     ,X
        EXG     A,B
        RTS

; D = a costume offset: mark the word there (keeps D and Y)
cn_mark PSHS    D
        ANDB    #7
        LDA     #1
        BRA     cn_rotin
cn_rot  LSLA
cn_rotin
        DECB
        BPL     cn_rot
        STA     BITS,U
        LDD     ,S
        LSRA
        RORB
        LSRA
        RORB
        LSRA
        RORB
        ADDD    #BITMAP
        TFR     D,X
        LDA     BITS,U
        ORA     ,X
        STA     ,X
        PULS    D,PC

cn_swapall
        LDY     #0                      ; swap the marked words
cn_swap LDB     BITMAP,Y
        BEQ     cn_swap3
        STB     BITS,U
        TFR     Y,D                     ; the offset of bit 0
        LSLB
        ROLA
        LSLB
        ROLA
        LSLB
        ROLA
        STD     AT,U
cn_bit  LSR     BITS,U
        BCC     cn_bit2
        LDD     AT,U
        BSR     cn_map
        LDD     ,X
        EXG     A,B
        STD     ,X
cn_bit2 INC     AT+1,U                  ; (stays within the group of 8)
        TST     BITS,U
        BNE     cn_bit
cn_swap3
        LEAY    1,Y
        CMPY    BYTES,U
        BLO     cn_swap
        LDB     #1
        RTS
cn_bad  CLRB
        RTS

        ENDSECTION
