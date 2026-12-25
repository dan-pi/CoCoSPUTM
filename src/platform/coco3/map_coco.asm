; SPUTM-CoCo - automatic restore of code/data window mappings on return
;
; SAVE_CS_AUTO_RESTORE / SAVE_DS_AUTO_RESTORE (src/map.h) call
; map_arm_auto_cs / map_arm_auto_ds from inside a CMOC function. CMOC
; functions with a stack frame start with PSHS U / LEAU ,S, so in the
; helper U is still the caller's frame and 2,U holds the caller's return
; address. The helper pushes {return address, mapping} onto a restore stack
; and replaces 2,U with the address of a trampoline. When the function
; returns (by any path), it lands in the trampoline, which pops its entry,
; puts the mapping back and jumps to the real return address, keeping D
; (the return value), U and Y.
;
; Entries are 7 bytes: return address (2), then slot 1 (CS) or slots 4-6
; and res_mapped (DS: on the CoCo a resource's address in the window
; depends on its page, so res_mapped belongs to the mapping). A function
; that arms both unwinds them in reverse order, because the second arm
; records the first trampoline as its return address.
;
; This code must live in main code (slots 2-3), never in a window it
; restores.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

MMU_SLOT1       EQU     $FFA1
MMU_SLOT4       EQU     $FFA4
MMU_SLOT5       EQU     $FFA5
MMU_SLOT6       EQU     $FFA6
ENTRY_SIZE      EQU     7
MAX_ENTRIES     EQU     32
BLK_HEAP_FIRST  EQU     $22             ; memmap.h

        SECTION code

_map_arm_auto_cs        EXPORT
_map_arm_auto_ds        EXPORT
_map_auto_depth         EXPORT
        IMPORT  _res_mapped

        IFDEF   MAP_HEAP_ASM
_map_ds_heap_page       EXPORT
; uint8_t *map_ds_heap_page(uint16_t page): map the 8K block holding this
; 256-byte heap page (and the two after it) at $8000. Called all the time,
; so in assembly. Stack: 0 return, 2 page.
_map_ds_heap_page
        LDD     2,S
        ASLB                            ; A = page >> 5
        ROLA
        ASLB
        ROLA
        ASLB
        ROLA
        ADDA    #BLK_HEAP_FIRST
        STA     MMU_SLOT4
        INCA
        STA     MMU_SLOT5
        INCA
        STA     MMU_SLOT6
        LDA     3,S
        ANDA    #$1F
        ORA     #$80                    ; $8000 + the page within the block
        CLRB
        STD     _res_mapped
        RTS
        ENDC

; push_entry: X <- address of a new entry, filled with 2,U (return address)
; Trashes D. Stops with SWI if the stack overflows (a bug, not a runtime case).
push_entry
        LDB     _map_auto_depth
        CMPB    #MAX_ENTRIES
        BLO     push_ok
        SWI
push_ok
        LDA     #ENTRY_SIZE
        MUL
        LDX     #restore_stack
        ABX
        INC     _map_auto_depth
        LDD     2,U
        STD     ,X
        RTS

; pop_entry: X <- address of the top entry, removed from the stack.
pop_entry
        DEC     _map_auto_depth
        LDB     _map_auto_depth
        LDA     #ENTRY_SIZE
        MUL
        LDX     #restore_stack
        ABX
        RTS

_map_arm_auto_cs
        BSR     push_entry
        LDA     MMU_SLOT1
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        STA     2,X
        LDD     #cs_trampoline
        STD     2,U
        RTS

_map_arm_auto_ds
        BSR     push_entry
        LDA     MMU_SLOT4
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        STA     2,X
        LDA     MMU_SLOT5
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        STA     3,X
        LDA     MMU_SLOT6
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        STA     4,X
        LDD     _res_mapped
        STD     5,X
        LDD     #ds_trampoline
        STD     2,U
        RTS

cs_trampoline
        PSHS    D
        BSR     pop_entry
        LDA     2,X
        STA     MMU_SLOT1
        LDX     ,X
        PULS    D
        JMP     ,X

ds_trampoline
        PSHS    D
        BSR     pop_entry
        LDA     2,X
        STA     MMU_SLOT4
        LDA     3,X
        STA     MMU_SLOT5
        LDA     4,X
        STA     MMU_SLOT6
        LDD     5,X
        STD     _res_mapped
        LDX     ,X
        PULS    D
        JMP     ,X

        ENDSECTION

        SECTION bss
_map_auto_depth RMB     1
restore_stack   RMB     ENTRY_SIZE*MAX_ENTRIES
        ENDSECTION
